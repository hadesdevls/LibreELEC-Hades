# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Hades (3.1): a picture asks once which one it is in the look that there is, also when the look is as it comes and nothing
# has changed since the start: the number of the look (guilib/HadesLook.cpp) is never the one that a picture has while it
# has not asked (guilib/GUITexture.h). With the two the same, the cards of the backgrounds were empty until something was
# changed. Then each of these with one thing changed: it must be told.
# usage: first_look.py <kodi tree>
import re
import sys
from pathlib import Path

GUILIB = Path(sys.argv[1]) / 'xbmc/guilib'
texts = {name: (GUILIB / name).read_text(encoding='utf-8') for name in ('HadesLook.cpp', 'HadesLook.h', 'GUITexture.h', 'GUITexture.cpp')}


def wrong(texts):
    first = re.search(r'uint32_t CHadesLook::s_pieces\{(\d+)\};', texts['HadesLook.cpp'])
    never = re.search(r'uint32_t m_pieceSeen\{(\d+)\};', texts['GUITexture.h'])
    if not first or not never or first[1] == never[1]:
        yield 'a picture that never asked is taken for one that did'
    # what makes it ask again gives it that same number, and the number of the look only goes up
    again = re.findall(r'm_pieceSeen = (\d+);', texts['GUITexture.cpp'])
    if len(again) != 2 or never and set(again) != {never[1]}:
        yield f'what asks again: {again}'
    if re.findall(r's_pieces\s*(?:=|-|\+=)', texts['HadesLook.cpp']) or texts['HadesLook.cpp'].count('++s_pieces;') != 3:
        yield 'the number of the look does something else than going up'
    if texts['GUITexture.cpp'].count('  if (m_pieceSeen != CHadesLook::Pieces())\n    changed |= Repiece();\n') != 1:
        yield 'who asks'


fails = list(wrong(texts))
for name, old, new in (('HadesLook.cpp', 's_pieces{1}', 's_pieces{0}'), ('GUITexture.h', 'm_pieceSeen{0}', 'm_pieceSeen{1}'),
                       ('GUITexture.cpp', 'm_pieceSeen = 0;', 'm_pieceSeen = 1;'), ('HadesLook.cpp', '++s_pieces;', 's_pieces = 0;'),
                       ('GUITexture.cpp', 'if (m_pieceSeen != CHadesLook::Pieces())', 'if (m_pieceSeen < 0)')):
    if texts[name].count(old) < 1:
        fails.append(f'{name}: {old} is not there')
    elif not list(wrong(texts | {name: texts[name].replace(old, new, 1)})):
        fails.append(f'{name}: {new} in place of {old} was not seen')
for fail in fails:
    print('FAIL: the first look: ' + fail)
print('the first look: ' + ('every picture asks once' if not fails else 'not every picture asks'))
sys.exit(1 if fails else 0)
