#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drive the real Home controller with in-memory Kodi services and a scripted selector."""

from pathlib import Path
import re
import subprocess
import sys
import tempfile


def callbacks(source, screen):
    methods = re.findall(r'^bool (?:CanFill|Fills)Screen\(\).*?^}$', screen, re.M | re.S)
    if len(methods) != 2:
        raise ValueError('Expected one definition of each, CanFillScreen and FillsScreen')
    for name in ('AllocResources', 'OnInitWindow', 'OnDeinitWindow', 'OnAction', 'OnMessage',
                 'ScopeEnabled', 'ScopeChoice', 'ScopeOffer', 'ScopeNeedsLoad', 'ReflowHome'):
        matches = re.findall(r'^(?:bool|void) CGUIWindowHome::' + name + r'\(.*?^}$',
                             source, re.M | re.S)
        if len(matches) != 1:
            raise ValueError(f'Expected one GUIWindowHome definition of {name}')
        methods.append(matches[0])
    return '\n'.join(methods) + '\n'


def fallback(guilib):
    # Run the actual end of the window's visibility pass, before Home::FrameMove.
    source = (guilib / 'GUIWindow.cpp').read_text()
    passes = re.findall(r'^void CGUIWindow::DoProcess\(.*?^}$', source, re.M | re.S)
    if len(passes) != 1:
        raise ValueError('Expected one GUIWindow::DoProcess')
    focus = re.findall(r'^  if \(m_active\)\n  \{[^{}]+\n  \}(?=\n\}$)', passes[0], re.M)
    macros = (guilib / 'GUIMacros.h').read_text()
    action = re.findall(r'^#define SET_CONTROL_FOCUS\(.*?^  \} while \(0\)$', macros, re.M | re.S)
    if len(action) != 1 or len(focus) != 1 or 'SET_CONTROL_FOCUS(' not in focus[0]:
        raise ValueError('Expected the default focus fallback and its message')
    return action[0] + '\n' + focus[0] + '\n#undef SET_CONTROL_FOCUS\n'


def build(windows, work, edits={}, program='home_sources'):
    # Only the includes for external Kodi services are replaced. Compile the
    # controller, its declarations and the stored settings implementation together, with one of the
    # programs that check them. Edits are the changes of a mutant (home_sources_mutants.py), and time
    # is the clock of the test.
    root = windows.parent
    names = ('windows/HomePins.h', 'windows/HomeMenu.h', 'windows/HomeNotes.h', 'windows/HomeSources.h',
             'windows/HomeCatalogue.h', 'windows/HomeNext.h', 'windows/HomeRows.h', 'windows/HomeContinue.h',
             'windows/HomeShelves.h', 'windows/GUIWindowHome.h', 'windows/HomeFind.h', 'utils/FoldText.h',
             'windows/GUIWindowHadesSearch.h', 'windows/GUIWindowHadesRows.h',
             'windows/HomeSources.cpp', 'windows/HomeShelves.cpp', 'windows/HomeEditor.cpp',
             'windows/GUIWindowHadesSearch.cpp', 'windows/GUIWindowHadesRows.cpp',
             'interfaces/generic/ScriptText.h',
             'interfaces/generic/ScriptText.cpp', 'filesystem/PluginRequest.h',
             'utils/FoldText.cpp', 'utils/SmallFile.h', 'utils/Variant.h', 'utils/Variant.cpp')
    if program == 'home_continue': # what goes on is the real one there, and only told of in the others
        names += ('windows/HomeContinue.cpp',)
    # Names that a file has for itself, and that others have too: here they are compiled together.
    own = {'windows/HomeShelves.cpp': 'ID_MENU|FRESH|MAX_LOADING|ROWS_AHEAD|FIRST|ID_HERO|ID_SCENE|SCENE_DELAY|Playing',
           'windows/GUIWindowHadesRows.cpp': 'SKIN_FILE|ID_LIST|ID_BUTTON|ID_OTHER',
           'windows/HomeContinue.cpp': 'Video|Kept|Launch|State|STATES|Now|Read|Write|Known|Ask|Keep|Complete|Tell|VERSION|'
                                       'FILE_NAME|MAX_FILE|MAX_ADDRESS|MAX_KEPT|Translated|AddonIsThere|FolderUnlocked'}
    kept = '|'.join(re.escape(Path(name).name) for name in names if name.endswith('.h'))
    for name in names:
        source = (root / name).read_text()
        for old, new in edits.get(name, ()):
            if source.count(old) != 1:
                raise ValueError(f'{name}: expected once: {old!r}')
            source = source.replace(old, new)
        source = re.sub(rf'^#include "(?!(?:{kept})").*"$', '', source, flags=re.M)
        source = source.replace('std::chrono::steady_clock', 'TestClock')
        if name in own:
            source = re.sub(rf'(?<!::)(?<!\.)\b({own[name]})\b', ('THESE' if 'Shelves' in name else 'ROWS' if 'Rows' in name else 'GOES') + r'_\1', source)
        (work / Path(name).name).write_text(source)
    static = (root / 'guilib/listproviders/StaticProvider.cpp').read_text()
    methods = re.findall(r'^bool CStaticListProvider::Reorder\(.*?^}$', static, re.S | re.M)
    if len(methods) != 1:
        raise ValueError('Expected one static list reorder function')
    (work / 'static_order.inc').write_text(methods[0] + '\n')
    actions = (windows / 'GUIWindowHome.cpp').read_text()
    for old, new in edits.get('windows/GUIWindowHome.cpp', ()):
        actions = actions.replace(old, new)
    (work / 'callbacks.inc').write_text(callbacks(actions,
                                                   (root / 'guilib/WideScreen.cpp').read_text()))
    (work / 'fallback.inc').write_text(fallback(windows.parent / 'guilib'))
    exe = work / program
    subprocess.run(['g++', '-std=c++20', '-O0' if edits else '-O1', '-w', '-c', 'Variant.cpp', '-o', 'Variant.o'],
                   cwd=work, check=True)
    subprocess.run(['g++', '-std=c++20', '-O0' if edits else '-O1', '-pthread', '-Wall', '-Wextra',
                    '-w' if edits else '-Werror',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=all', '-I', work,
                    Path(__file__).resolve().with_name(program + '.cpp'), work / 'Variant.o',
                    '-o', exe],
                   cwd=work, check=True)
    return exe


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as directory:
        exe = build(Path(sys.argv[1]).resolve() / 'xbmc/windows', Path(directory))
        subprocess.run([exe], check=True, timeout=15)
