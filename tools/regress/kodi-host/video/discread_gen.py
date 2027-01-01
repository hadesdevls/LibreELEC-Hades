#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The read of a Blu-ray with menus (CDVDInputStreamBluray::ReadDisc()), cut out of Kodi for discread_test.cpp."""
import sys
from pathlib import Path

s = (Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/DVDInputStreams/DVDInputStreamBluray.cpp').read_text(encoding='utf-8')
head = 'int CDVDInputStreamBluray::ReadDisc('
assert s.count(head) == 1
i = s.index(head)
(Path(sys.argv[2]) / 'discread_cut.h').write_text(s[i:s.index('\n}\n', i) + 3], encoding='utf-8')
print('ok')
