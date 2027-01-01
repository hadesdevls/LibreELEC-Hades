#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""text_again.py <Kodi source>: a text is laid out again once the fonts are made again, and never for nothing.

Update(), UpdateW(), IsStale(), IsRecolored() and the rest of guilib/GUITextLayout.cpp that decide it, what counts the
fonts (guilib/GUIFont.h, GUIFontManager::ReloadTTFFonts()) and CGUIListLabel::UpdateInfo(), as they are in the source.
Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

LAYOUT, HEAD, FONT = 'guilib/GUITextLayout.cpp', 'guilib/GUITextLayout.h', 'guilib/GUIFont.h'
MANAGER, LIST = 'guilib/GUIFontManager.cpp', 'guilib/GUIListLabel.cpp'
CHANGES = (
    (LAYOUT, '!m_lastUpdateW && !IsRecolored() && !IsStale())', '!m_lastUpdateW && !IsRecolored())'),
    (LAYOUT, ' && m_lastUpdateW && !IsRecolored() && !IsStale())', ' && m_lastUpdateW && !IsRecolored())'),
    (LAYOUT, '  m_fontsSeen = CGUIFont::TimesMade();\n', ''),
    (LAYOUT, 'return m_fontsSeen != CGUIFont::TimesMade();', 'return true;'),
    (HEAD, 'IsRecolored() && !IsStale() && ', 'IsRecolored() && '),
    (FONT, '{ ++s_timesMade; }', '{}'),
    (MANAGER, '  CGUIFont::MadeAgain();\n', ''),
    (LIST, ' && !m_label.IsStale())', ')'),
    (LIST, '!m_bInvalidated && !m_label', '!m_label'),
)


def cut(text, name):
    found = re.findall(r'^[\w:<> ]+[ *&]' + re.escape(name) + r'\(.*?^}$', text, re.S | re.M)
    if len(found) != 1:
        raise ValueError(f'{len(found)} of {name}')
    return found[0]


def run(tree, change=None):
    texts = {name: (tree / 'xbmc' / name).read_text() for name in (LAYOUT, HEAD, FONT, MANAGER, LIST)}
    if change:
        name, old, new = change
        if texts[name].count(old) != 1:
            raise ValueError(f'{name}: expected once: {old!r}')
        texts[name] = texts[name].replace(old, new)
    # (default arguments stay in the class of the test)
    layout = '\n'.join(cut(texts[LAYOUT], f'CGUITextLayout::{one}') for one in
                       ('IsRecolored', 'IsStale', 'Update', 'UpdateW', 'UpdateCommon', 'UpdateStyled'))
    recolored, = re.findall(r'^  bool IsRecolored\(const std::string& text\) const\n  \{.*?^  \}$', texts[HEAD], re.S | re.M)
    count = '\n'.join(re.findall(r'^  (?:static|inline static) .*(?:TimesMade|MadeAgain|s_timesMade).*$', texts[FONT], re.M))
    # what the manager does once it has gone over all of the fonts
    after = cut(texts[MANAGER], 'GUIFontManager::ReloadTTFFonts').rsplit('\n  }\n', 1)[1]
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, text in (('layout.inc', layout), ('recolored.inc', recolored), ('count.inc', count),
                           ('after.inc', 'void Reload()\n{\n' + after + '\n'), ('list.inc', cut(texts[LIST], 'CGUIListLabel::UpdateInfo'))):
            (work / name).write_text(text)
        shutil.copy(Path(__file__).with_name('text_again.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', 'text_again.cpp', '-o', 'again'], check=True, cwd=work)
        return subprocess.run([work / 'again'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout + got.stderr, end='')
    if got.returncode or '--quick' in sys.argv:
        sys.exit(got.returncode)
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('NOT SEEN:', change)
    print(f'Changes caught: {sum(caught)}/{len(CHANGES)}')
    sys.exit(0 if all(caught) else 1)
