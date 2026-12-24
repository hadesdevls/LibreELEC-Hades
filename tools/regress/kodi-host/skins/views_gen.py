# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# views_gen.py <Kodi tree> <folder>: the functions of Kodi that choose the view of a folder and the item it opens with,
# for views_test.cpp
import sys
from pathlib import Path


def method(source, start):
    if source.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = source.index(start)
    return source[first:source.index('\n}\n', first)] + '\n}\n\n'


root, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])
control = (root / 'view/GUIViewControl.cpp').read_text(encoding='utf-8')
media = (root / 'windows/GUIMediaWindow.cpp').read_text(encoding='utf-8')
video = (root / 'video/windows/GUIWindowVideoNav.cpp').read_text(encoding='utf-8')
with (out / 'views.inc').open('w', encoding='utf-8') as f:
    f.write(method(control, 'void CGUIViewControl::SetCurrentView('))
    f.write(method(control, 'int CGUIViewControl::GetView('))
    f.write(method(control, 'int CGUIViewControl::GetDefaultView('))
    f.write(method(media, 'void CGUIMediaWindow::RestoreSelectedItemFromHistory('))
    f.write(method(media, 'int CGUIMediaWindow::GetFirstItemIndex('))
    f.write(method(video, 'void CGUIWindowVideoNav::SelectDefaultItem('))
