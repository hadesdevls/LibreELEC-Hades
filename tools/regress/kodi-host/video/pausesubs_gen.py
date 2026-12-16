#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""pausesubs_gen.py <kodi tree> <out>: Kodi's DVDOverlayContainer.cpp for pausesubs_test.cpp, as it is but for the
buttons of a DVD's menu (UpdateOverlayInfo() and the navigator it needs, libdvdnav's: pausesubs_test.cpp reads its
source instead), into <out>/DVDOverlayContainer.cpp. Exits with an error where the file is not as expected."""
import os
import sys

K, OUT = sys.argv[1], sys.argv[2]
src = open(os.path.join(K, 'xbmc/cores/VideoPlayer/DVDOverlayContainer.cpp'), encoding='utf-8').read()

inc = '#include "DVDInputStreams/DVDInputStreamNavigator.h"\n'
if src.count(inc) != 1:
    sys.exit('pausesubs_gen.py: the include of the navigator is not there once')
src = src.replace(inc, '')

head = 'void CDVDOverlayContainer::UpdateOverlayInfo('
if src.count(head) != 1:
    sys.exit('pausesubs_gen.py: UpdateOverlayInfo() is not there once')
i = src.index(head)
j = src.index('{', i)
depth = 0
for k in range(j, len(src)):
    if src[k] == '{':
        depth += 1
    elif src[k] == '}':
        depth -= 1
        if depth == 0:
            break
src = src[:i] + src[k + 1:]

os.makedirs(OUT, exist_ok=True)
with open(os.path.join(OUT, 'DVDOverlayContainer.cpp'), 'w', encoding='utf-8') as f:
    # (DVDOverlay.h as Kodi has it: an unused parameter)
    f.write('#pragma GCC diagnostic ignored "-Wunused-parameter"\n' + src)
print('pausesubs_gen.py: %s' % os.path.join(OUT, 'DVDOverlayContainer.cpp'))
