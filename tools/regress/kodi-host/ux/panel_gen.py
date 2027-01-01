# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Use the same include preparation, panel loading and second press as the player.
from pathlib import Path
import sys


def between(source, start, end):
    if source.count(start) != 1:
        raise ValueError('expected one ' + start)
    first = source.index(start)
    return source[first:source.index(end, first)]


def method(source, start):
    return between(source, start, '\n}\n') + '\n}\n'


def main(kodi, output):
    root = kodi / 'xbmc'
    gui = (root / 'guilib/GUIWindow.cpp').read_text()
    panel = (root / 'dialogs/GUIDialogPlayerProcessInfo.cpp').read_text()
    fallback = (root / 'dialogs/GUIDialogHadesPlayerInfo.cpp').read_text()
    # (3.1: between the two, the shape of a wide screen, WideWindow.h)
    if gui.count('const auto prepared = Prepare(m_windowXMLRootElement);') != 1 or gui.count('return Load(prepared.get());') != 1:
        raise ValueError('check which copy the skin loads')
    if '{"hadesplayerinfo", WINDOW_DIALOG_HADES_PLAYER_INFO}' not in (root / 'input/WindowTranslator.cpp').read_text():
        raise ValueError('missing direct player information window')
    with (output / 'panel.inc').open('w') as f:
        f.write(method(gui, 'std::unique_ptr<TiXmlElement> CGUIWindow::Prepare('))
        f.write(between(panel, 'bool CGUIDialogPlayerProcessInfo::OnAction(',
                        'bool CGUIDialogPlayerProcessInfo::ProcessDue('))
        for name in ('OnAction', 'Load'):
            f.write(method(fallback, 'bool CGUIDialogHadesPlayerInfo::' + name + '('))


if __name__ == '__main__':
    main(*map(Path, sys.argv[1:]))
