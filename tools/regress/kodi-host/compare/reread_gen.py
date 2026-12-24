#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The window system's own functions for a picture profile chosen while the video plays, and the type of the bridge's
mapping without libplacebo's headers, for reread_test.cpp.

Usage: reread_gen.py <Kodi tree> <folder for the pieces>
"""
from pathlib import Path
import shutil
import sys

root, out = Path(sys.argv[1]), Path(sys.argv[2])


def block(src, head, end='\n}'):
    assert src.count(head) == 1, head
    start = src.index(head)
    return src[start:src.index(end, start) + len(end)] + '\n'


window = (root / 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')
bridge = (root / 'tools/dvbridge/dvbridge_placebo.h').read_text(encoding='utf-8')
shutil.copyfile(root / 'tools/dvbridge/dvbridge_shape.h', out / 'dvbridge_shape.h')
types = '#pragma once\n#include "dvbridge_shape.h"\n#include <cstring>\n'
for name in ('gamut', 'target', 'curve'):
    types += block(bridge, 'enum dvbridge_hdr10_' + name + ' {', '\n};')
types += block(bridge, 'struct dvbridge_hdr10_mapping {', '\n};')
types += 'enum {\n    DVBRIDGE_EXPAND_OFF = 0,\n    DVBRIDGE_EXPAND_HIGHLIGHTS = 1,\n    DVBRIDGE_EXPAND_MIDTONES = 2,\n};\n'
types += 'inline int dvbridge_brighter_start_step(int v) { return v; }\ninline int dvbridge_brighter_held_step(int v) { return v; }\n'
types += 'bool dvbridge_hdr10_mapping_valid(const struct dvbridge_hdr10_mapping *m);\n'
types += block(bridge, 'static inline bool dvbridge_hdr10_mapping_same(')
(out / 'dvbridge_placebo.h').write_text(types, encoding='utf-8')
code = ''
for head in ('void CWinSystemGbmGLESContext::DVProfileChanged()',
             'KODI::SETTINGS::PROFILES::COMPARE::Route CWinSystemGbmGLESContext::PictureProfileRoute() const',
             'void CWinSystemGbmGLESContext::ProfileMappingsReread()'):
    code += block(window, head) + '\n'
(out / 'reread_window.inc').write_text(code, encoding='utf-8')
