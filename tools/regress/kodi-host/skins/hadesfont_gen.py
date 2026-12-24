# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# hadesfont_gen.py <Kodi tree> <folder>: how Kodi finds a font by its name (GUIFontManager.cpp), for hadesfont_test.cpp
import sys
from pathlib import Path


def between(source, start, end):
    if source.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = source.index(start)
    return source[first:source.index(end, first) + len(end)] + '\n'


source = (Path(sys.argv[1]) / 'xbmc/guilib/GUIFontManager.cpp').read_text(encoding='utf-8')
with (Path(sys.argv[2]) / 'hadesfont.inc').open('w', encoding='utf-8') as f:
    f.write(between(source, 'struct HadesFont\n', '}}};\n'))
    f.write(between(source, 'CGUIFont* GUIFontManager::GetFont(', '\n}\n'))
    f.write(between(source, 'CGUIFont* GUIFontManager::LoadHadesFont(', '\n}\n'))
