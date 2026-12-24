#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""weight_gen.py <kodi tree> <out>: <out>/weight_pieces.h, the FreeType library of Kodi (class CFreeTypeLibrary of
xbmc/guilib/GUIFontTTF.cpp) and the name that a loaded font file has (GUIFontManager::GetFontIdent()), word for word."""
import os
import re
import sys

guilib = os.path.join(sys.argv[1], 'xbmc/guilib')


def piece(name, start, end):
    found = re.findall('^' + re.escape(start) + '.*?^' + re.escape(end) + '$',
                       open(os.path.join(guilib, name), encoding='utf-8').read(), re.M | re.S)
    if len(found) != 1:
        sys.exit('%s: %d of %s' % (name, len(found), start))
    return found[0] + '\n'


os.makedirs(sys.argv[2], exist_ok=True)
with open(os.path.join(sys.argv[2], 'weight_pieces.h'), 'w', encoding='utf-8') as out:
    out.write(piece('GUIFontTTF.cpp', 'class CFreeTypeLibrary\n', '};'))
    out.write(piece('GUIFontManager.cpp', 'std::string GUIFontManager::GetFontIdent(', '}'))
