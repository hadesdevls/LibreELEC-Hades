# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# scriptdialog_gen.py <Kodi tree> <folder>: what the window manager does with the messages of the dialogs of scripts, and
# how they are sent (GUIWindowManager.cpp, WindowDialogMixin.cpp), for scriptdialog_test.cpp
import sys
from pathlib import Path


def between(source, start, end):
    if source.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = source.index(start) + len(start)
    return source[first:source.index(end, first)] + '\n'


root, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])
manager = (root / 'guilib/GUIWindowManager.cpp').read_text(encoding='utf-8')
mixin = (root / 'interfaces/legacy/WindowDialogMixin.cpp').read_text(encoding='utf-8')
with (out / 'scriptdialog.inc').open('w', encoding='utf-8') as f:
    f.write('void Manager::Handle(ThreadMessage* pMsg)\n{\n  switch (pMsg->dwMessage)\n  {\n  case TMSG_GUI_PYTHON_DIALOG:\n')
    f.write(between(manager, '  case TMSG_GUI_PYTHON_DIALOG:\n', '\n#endif') + '  }\n}\n')
    f.write('void WindowDialogMixin::show()' + between(mixin, 'void WindowDialogMixin::show()', '\n    }\n') + '    }\n')
    f.write('void WindowDialogMixin::close()' + between(mixin, 'void WindowDialogMixin::close()', '\n    }\n') + '    }\n')
