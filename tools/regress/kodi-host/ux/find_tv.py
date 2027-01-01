#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""find_tv.py <Kodi source>: which channels the search of Hades finds, and in which order.

windows/HomeFindTv.h and windows/HomeFind.h of the source, with its utils/FoldText.cpp. Each of the changes listed below must make
the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import shutil
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parent))
from home_first import CONVERTER  # noqa: E402

TV, FIND, FOLD = 'windows/HomeFindTv.h', 'windows/HomeFind.h', 'utils/FoldText.cpp'
CHANGES = (
    (TV, 'best.size() >= limit || have[place] || ', 'best.size() >= limit || '),
    (TV, 'best.size() >= limit || have[place] || ', 'have[place] || '),
    (TV, '(by != By::CHANNEL && !tells(place, by))', 'false'),
    (TV, '(by != By::CHANNEL && !tells(place, by))', '!tells(place, by)'),
    (TV, '(by != By::CHANNEL && !tells(place, by))', '(by == By::NOW && !tells(place, by))'),
    (TV, '(by != By::CHANNEL && !tells(place, by))', '(by == By::NEXT && !tells(place, by))'),
    (TV, 'channels.numbers[place] == words', 'false'),
    (TV, 'channels.numbers[place] == words', 'channels.numbers[place].starts_with(words)'),
    (TV, 'for (const size_t place : Best(channels.names, words, limit))\n    add(place, By::CHANNEL);\n', ''),
    (TV, 'std::pair{&channels.now, By::NOW}, std::pair{&channels.next, By::NEXT}',
     'std::pair{&channels.next, By::NEXT}, std::pair{&channels.now, By::NOW}'),
    (TV, 'std::pair{&channels.next, By::NEXT}', 'std::pair{&channels.next, By::NOW}'),
    (TV, 'Best(*programmes, words, programmes->size())', 'Best(*programmes, words, limit)'),
    (TV, 'static_cast<size_t>((*programmes)[found].id)', 'found'),
    (FIND, '"videodb://movies/genres/", "videodb://tvshows/genres/"', '"videodb://movies/genres/"'),
    (FIND, 'end != 0 && ', ''),
    (FIND, 'end != std::string_view::npos && url.substr(end) == "/"', 'true'),
    (FIND, 'url.substr(end) == "/"', 'url.substr(end).starts_with("/")'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name in (TV, FIND, FOLD, 'utils/FoldText.h'):
            text = (tree / 'xbmc' / name).read_text()
            if change and change[0] == name:
                if text.count(change[1]) != 1:
                    raise ValueError(f'{name}: expected once: {change[1]!r}')
                text = text.replace(change[1], change[2])
            (work / name).parent.mkdir(exist_ok=True)
            (work / name).write_text(text)
        (work / 'utils/CharsetConverter.h').write_text(CONVERTER)
        shutil.copy(Path(__file__).with_name('find_tv.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', 'find_tv.cpp', FOLD, '-o', 'find'], check=True, cwd=work)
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
