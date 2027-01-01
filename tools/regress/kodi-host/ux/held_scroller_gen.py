# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The CScroller of the Kodi tree (guilib/VisibleEffect.h and .cpp) by itself, for held_scroller_test.cpp.
# Usage: held_scroller_gen.py <Kodi tree> <header to write>
from pathlib import Path
import re
import sys

guilib = Path(sys.argv[1]) / 'xbmc/guilib'
head = (guilib / 'VisibleEffect.h').read_text()
source = (guilib / 'VisibleEffect.cpp').read_text()
start = head.index('class CScroller\n')
out = ['#pragma once\n#include "guilib/Tween.h"\n#include <memory>\n#include <utility>\n',
       # (3.1: how long the movements of the look last, and whether there are any: HadesLook.h)
       'struct CHadesLook\n{\n  inline static bool still = false;\n'
       '  static unsigned int FadeTime(unsigned int asked) { return still ? 0 : asked; }\n};\n',
       head[start:head.index('\n};\n', start) + 4]]
parts = re.findall(r'^(?:\w[\w&: ]* )?CScroller(?:&\s+CScroller)?::.*?^}\n|^CScroller::~CScroller\(\) = default;\n', source,
                   re.M | re.S)
if len(parts) < 7:
    sys.exit('held_scroller_gen.py: %d members of CScroller found' % len(parts))
Path(sys.argv[2]).write_text('\n'.join(out + parts))
