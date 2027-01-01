#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""wide_window.py <Kodi source>: the windows of the skin in the shape of a 2.35:1 or 2.40:1 screen.

guilib/WideWindow.cpp of the source, with the TinyXML of the build folder (REGRESS_LE_BUILD): where each kind of control
ends up, and the menu of a thing. Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

WIDE = 'guilib/WideWindow.cpp'
MENU = 'dialogs/GUIDialogContextMenu.cpp'
WINDOW = 'guilib/GUIWindow.cpp'
USR = Path(os.environ['REGRESS_LE_BUILD']) / 'toolchain/x86_64-libreelec-linux-gnu/sysroot/usr'
CHANGES = (
    ('constexpr float MARGIN = 140;', 'constexpr float MARGIN = 90;'),
    ('constexpr float MARGIN = 140;', 'constexpr float MARGIN = 350;'),
    ('piece.way == Way::STAY && !piece.byItself && piece.width >= width * LARGE', 'false'),
    (' && piece.width >= width * LARGE &&', ' &&'),
    ('other.left >= end - MIDDLE &&\n                                       other.left <= end + NEXT;', 'other.left >= end - MIDDLE;'),
    ('other.way == Way::MOVE && other.left >= end - MIDDLE &&', 'other.way == Way::MOVE &&'),
    ('    if (left <= MARGIN && right <= MARGIN)\n      return Way::GROW;\n', ''),
    ('    if (std::abs(left - right) <= 2 * MIDDLE)\n      return Way::MIDDLE;\n', ''),
    ('return left >= parent / 2 ? Way::MOVE : Way::GROW;', 'return Way::GROW;'),
    ('return left >= parent / 2 ? Way::MOVE : Way::GROW;', 'return Way::MOVE;'),
    ('return m_dialog ? Way::MIDDLE : Way::MOVE;', 'return Way::MOVE;'),
    ('return m_dialog ? Way::MIDDLE : Way::MOVE;', 'return Way::MIDDLE;'),
    ('return m_dialog && left > MARGIN ? Way::MIDDLE : Way::STAY;', 'return Way::STAY;'),
    ('return m_dialog && left > MARGIN ? Way::MIDDLE : Way::STAY;', 'return m_dialog ? Way::MIDDLE : Way::STAY;'),
    ('left = control.FirstChildElement("posx");', ';'),
    ('      piece.grows = more * part;\n', '      piece.grows = more;\n'),
    ('        piece.grows = more;\n      }\n      else if (!left)', '      }\n      else if (!left)'),
    ('        piece.left = end - piece.width;\n        piece.way = Way::MOVE;\n', '        piece.left = end - piece.width;\n'),
    ('        said != WAYS.end())', '        false)'),
    ('type == "videowindow" || type == "visualisation" || type == "gamewindow"', 'false'),
    ('const auto [first, last] =\n          type == "group" ? Extent(control, piece.width) ', 'const auto [first, last] = false ? Extent(control, piece.width)\n'),
    ('if (piece.left > MARGIN && last > first)', 'if (last > first)'),
    ('    if (piece.way == Way::KEEP)\n      return;\n', ''),
    ('piece.way == Way::MIDDLE ? more / 2 : 0;', 'piece.way == Way::MIDDLE ? more : 0;'),
    ('        if (!control.FirstChildElement("width"))\n          Set(control, "width", piece.width);\n', ''),
    ('    MoveCentres(control, moved + grown / 2);\n', ''),
    ('MoveCentres(control, moved + grown / 2);', 'MoveCentres(control, moved + grown);'),
    ('      if (name == "animation")\n        MoveCentres(*child, by);\n', ''),
    ('(type == "grouplist" && !IsHorizontal(control))', 'type == "grouplist"'),
    ('(type == "grouplist" && !IsHorizontal(control))', 'false'),
    ('      if (IsHorizontal(control))\n        return;\n', ''),
    ('line >= width * 0.6f || Attribute', 'Attribute'),
    (' || Attribute(control, "hadeswide") == "share"', ''),
    ('more / std::max(std::floor(width / line), 1.0f)', 'more'),
    ('return gap <= LOOSE ? gap : 0;', 'return gap;'),
    ('return gap <= LOOSE ? gap : 0;', 'return 0;'),
    ('          Inside(*child, line, by);\n', '          ;\n'),
    ('if (piece.width >= parent - 2 * MIDDLE)', 'if (false)'),
    ('if (piece.width >= parent - 2 * MIDDLE)', 'if (piece.width >= parent - 200)'),
    ('if (part == 0.5f)', 'if (true)'),
    ('if (part == 0.5f)', 'if (false)'),
    ('piece.left = (fromRight ? parent - place : place)', 'piece.left = place'),
    ('piece.way = m_dialog ? Way::MIDDLE : WayOf(piece.left, piece.width, parent);', 'piece.way = Way::MIDDLE;'),
    ('piece.way = m_dialog ? Way::MIDDLE : WayOf(piece.left, piece.width, parent);', 'piece.way = WayOf(piece.left, piece.width, parent);'),
    ('piece.place + (fromRight ? more - by : by)', 'piece.place + by'),
    ('piece.way == Way::STAY   ? grown / 2', 'piece.way == Way::STAY   ? 0'),
    ('piece.way == Way::MOVE ? more - grown / 2', 'piece.way == Way::MOVE ? more'),
    ('    if (grows)\n      Set(*piece.control, "width", piece.width + more);\n', ''),
    ('    MoveCentres(*piece.control, by);\n', ''),
    ('    if (grown > 0)\n      Grow(*piece.control, piece.width, grown);\n', ''),
    ('> m_coordsRes.iWidth + side)', '> m_coordsRes.iWidth)'),
    ('posX = m_coordsRes.iWidth + side - GetWidth();', 'posX = m_coordsRes.iWidth - GetWidth();'),
    ('if (posX < -side)', 'if (posX < 0)'),
    ('posX = -side;', 'posX = 0;'),
    ('place && *place > width / 2)', 'place)'),
    ('          Set(*part, *place + more);\n', '          ;\n'),
    ('        Set(*part, *size + more);\n', '        ;\n'),
    ('if (window.FirstChildElement("coordinates"))', 'if (false)'),
    ('if (window.FirstChildElement("coordinates"))\n    return true;', 'if (window.FirstChildElement("coordinates"))\n    return false;'),
    ('if (side <= 0 || ', 'if ('),
    ('"special://xbmc/system/hades/overlays/"', '"special://xbmc/none/"'),
    ('    case WINDOW_DIALOG_HADES_MINI_INFO: // (it is placed as a whole)\n', ''),
    ('Set(all, "left", static_cast<float>(-side));', 'Set(all, "left", 0);'),
)


def run(tree, change=None):
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        menu, = re.findall(r'^void CGUIDialogContextMenu::SetPosition\(.*?^}$', (tree / 'xbmc' / MENU).read_text(), re.S | re.M)
        which, = re.findall(r'^bool CGUIWindow::CanBeWide\(.*?^}$', (tree / 'xbmc' / WINDOW).read_text(), re.S | re.M)
        texts = {'WideWindow.cpp': (tree / 'xbmc' / WIDE).read_text(), 'menu.inc': menu + '\n', 'which.inc': which + '\n'}
        if change and sum(text.count(change[0]) for text in texts.values()) != 1:
            raise ValueError(f'expected once: {change[0]!r}')
        for name, text in texts.items():
            (work / name).write_text(text.replace(*change) if change else text)
        shutil.copy(tree / 'xbmc/guilib/WideWindow.h', work)
        (work / 'utils').mkdir()
        (work / 'utils/XBMCTinyXML.h').write_text('#include "tinyxml.h"\n')
        shutil.copy(USR / 'include/tinyxml.h', work)
        shutil.copy(Path(__file__).with_name('wide_window.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-fsanitize=address,undefined',
                        '-fno-sanitize-recover=all', '-I.', 'wide_window.cpp', USR / 'lib/libtinyxml.a', '-o', 'wide'],
                       check=True, cwd=work, **({'stderr': subprocess.DEVNULL} if change else {}))
        return subprocess.run([work / 'wide'], capture_output=True, text=True, timeout=60)


if __name__ == '__main__':
    tree = Path(sys.argv[1]).resolve()
    got = run(tree)
    print(got.stdout + got.stderr, end='')
    if got.returncode or '--quick' in sys.argv:
        sys.exit(got.returncode)
    with ThreadPoolExecutor(int(os.environ.get('REGRESS_JOBS', '4'))) as pool:
        caught = list(pool.map(lambda change: run(tree, change).returncode != 0, CHANGES))
    for change, how in zip(CHANGES, caught):
        if not how:
            print('NOT SEEN:', change)
    print(f'Changes caught: {sum(caught)}/{len(CHANGES)}')
    sys.exit(0 if all(caught) else 1)
