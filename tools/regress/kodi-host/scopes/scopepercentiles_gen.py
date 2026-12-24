#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

# Reuse the real drawing thread and its publication probes. Exercise the
# render manager's actual guard and arguments with a counted boundary read,
# and the dialog's formatting with numbered translations.
from pathlib import Path
import subprocess
import sys

root = Path(sys.argv[1]) / 'xbmc'
out = Path(sys.argv[2])
vr = root / 'cores/VideoPlayer/VideoRenderers'
subprocess.run([sys.executable, str(Path(__file__).with_name('scopedrawer_gen.py')),
                str(root.parent), str(out)], check=True)
render = (vr / 'RenderManager.cpp').read_text()
dialog = (root / 'dialogs/GUIDialogHadesScopes.cpp').read_text()


def block(src, head, end):
    if src.count(head) != 1:
        raise ValueError(head)
    start = src.index(head)
    return src[start:src.index(end, start)] + '\n'


(out / 'scopetap.inc').write_text(block(render, '  if (presented && HADES_SCOPES::', '\n#endif'))
(out / 'scopewords.inc').write_text(block(dialog, '//! A number as the language of the interface writes it',
                                         'std::string SignalName('))
