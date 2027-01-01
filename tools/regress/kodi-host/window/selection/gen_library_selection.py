#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Emit a host fixture from a reviewed xbmc source directory. No build or launch."""
import sys
from pathlib import Path

SOURCES = (
    "filesystem/DirectoryHistory.cpp",
    "view/GUIViewControl.cpp",
    "windows/GUIMediaWindow.cpp",
    "video/windows/GUIWindowVideoBase.cpp",
    "video/windows/GUIWindowVideoNav.cpp",
)


def part(s, a, b):
    i = s.index(a)
    return s[i:s.index(b, i)]


def pick(s, marker):
    if s.count(marker) != 1:
        raise ValueError(marker)
    return part(s, marker, '\n}') + '\n}\n'


def emit(path, out):
    name = path.name
    data = path.read_text(encoding='utf-8')
    out.append('\n// '+name+'\n')
    if name == 'DirectoryHistory.cpp':
        out.append(data[data.index('const std::string& CDirectoryHistory::CPathHistoryItem'):])
    elif name == 'GUIViewControl.cpp':
        for mark in ('int CGUIViewControl::GetSelectedItem(const CGUIControl',
                     'int CGUIViewControl::GetSelectedItem()',
                     'std::string CGUIViewControl::GetSelectedItemPath(',
                     'void CGUIViewControl::SetSelectedItem(int',
                     'void CGUIViewControl::SetSelectedItem(const std::string',
                     'void CGUIViewControl::Clear()'):
            out.append(pick(data, mark))
    elif name == 'GUIMediaWindow.cpp':
        for mark in ('bool SameNavigationPath(',
                     'void CGUIMediaWindow::GetDirectoryHistoryString(',
                     'void CGUIMediaWindow::SaveSelectedItemInHistory(',
                     'void CGUIMediaWindow::RestoreSelectedItemFromHistory(',
                     'int CGUIMediaWindow::GetFirstItemIndex(',
                     'void CGUIMediaWindow::SaveControlStates(',
                     'void CGUIMediaWindow::RestoreControlStates(',
                     'void CGUIMediaWindow::ClearFileItems(',
                     'bool CGUIMediaWindow::Refresh('):
            out.append(pick(data, mark))
        upd = pick(data, 'bool CGUIMediaWindow::Update(')
        # The omitted middle prepares labels, source buttons, filters, caching and thumbnails.
        # Keep the exact code that surrounds the selection save, query, bind and restore.
        middle = part(upd, '  if (URIUtils::IsLibraryFolder(pathNoFilter)',
                      '  // Filter and group the items if necessary')
        if any(key in middle for key in ('m_viewControl', 'SaveSelected', 'RestoreSelected')):
            raise ValueError('Check the changed selection flow in CGUIMediaWindow::Update')
        root = ('  if (URIUtils::PathEquals(path, GetRootPath()))\n'
                '    m_history.ClearPathHistory();\n')
        if middle.count(root) != 1 or middle.count('m_history') != 1:
            raise ValueError('Check the changed root-folder behavior')
        out.append(upd.replace(middle, '  (void)updateFilterPath;\n' + root))
        reset = part(data, '      if (message.GetParam1() == GUI_MSG_WINDOW_RESET)',
                     '      else if ( message.GetParam1() == GUI_MSG_REFRESH_THUMBS )')
        out.append('bool CGUIMediaWindow::ResetForProfile(CGUIMessage& message)\n{\n'
                   + reset + '  return false;\n}\n')
    elif name == 'GUIWindowVideoBase.cpp':
        out.append(pick(data, 'void CGUIWindowVideoBase::StopVideoLoader('))
        out.append(pick(data, 'bool CGUIWindowVideoBase::ShowInfoAndRefresh('))
        out.append(pick(data, 'bool CGUIWindowVideoBase::Update('))
    elif name == 'GUIWindowVideoNav.cpp':
        for mark in ('bool CGUIWindowVideoNav::Update(',
                     'int CGUIWindowVideoNav::GetFirstUnwatchedItemIndex(',
                     'void CGUIWindowVideoNav::SelectDefaultItem('):
            out.append(pick(data, mark))
    else:
        raise ValueError(name)


def main(root):
    header = (root / "windows/GUIMediaWindow.h").read_text(encoding="utf-8")
    members = part(header, '  unsigned int m_profileGeneration', '  std::unique_ptr<CGUIViewState>')
    expected = ("unsigned int m_profileGeneration{0}; unsigned int m_itemsProfile{0}; "
                "int64_t m_mediaOpening{0}; bool m_listingPending{false};")
    fields = [line for line in members.splitlines() if not line.lstrip().startswith("//")]
    if " ".join(fields).split() != expected.split():
        raise ValueError("Check the profile state in GUIMediaWindow.h")
    first = [line for line in header.splitlines() if 'm_isFirstEntry' in line or 'm_skipParentItem' in line]
    if len(first) != 2:
        raise ValueError("Check the first entry of a folder in GUIMediaWindow.h")
    hidden = [line for line in header.splitlines() if 'm_hideParentOf' in line]
    if len(hidden) != 1:
        raise ValueError("Check the lists without a row for the folder above in GUIMediaWindow.h")
    Path(sys.argv[2], 'generation.h').write_text(members + '\n'.join(first + hidden) + '\n', encoding='utf-8')
    out = ['#include "api.h"\nconstexpr int WINDOW_VIDEO_NAV=10025;\n']
    for source in SOURCES:
        emit(root / source, out)
    out.append('#include "suite.h"\n')
    sys.stdout.write(''.join(out))


if __name__ == '__main__':
    if len(sys.argv) != 3:
        raise SystemExit('Pass the xbmc source and test output directories')
    main(Path(sys.argv[1]))
