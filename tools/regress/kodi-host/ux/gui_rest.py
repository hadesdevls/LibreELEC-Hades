#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""gui_rest.py <Kodi source>: with nothing changing in the interface nothing is drawn, sent or cleared, and a change is
drawn once; and where the interface goes out from a buffer of its own, whatever is drawn is told to who sends it.

The regions (guilib/DirtyRegionTracker.*), CGUIWindowManager::Render() but for what is drawn, the wait of a title that is longer than
its place (guilib/GUIFont.*) and the clearing of the window's buffer (windowing/gbm/WinSystemGbmGLESContext.*), as they are
in the source. Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
import os
import re
import shutil
import subprocess
import sys
import tempfile

AGING, TRACKER, REST = 'guilib/DirtyRegionAging.h', 'guilib/DirtyRegionTracker.cpp', 'windowing/gbm/GuiRest.h'
TRACKERH = 'guilib/DirtyRegionTracker.h'
SOLVERS = 'guilib/DirtyRegionSolvers.cpp'
MANAGER, FONT, FONTH = 'guilib/GUIWindowManager.cpp', 'guilib/GUIFont.cpp', 'guilib/GUIFont.h'
GLES, GLESH = 'windowing/gbm/WinSystemGbmGLESContext.cpp', 'windowing/gbm/WinSystemGbmGLESContext.h'
CHANGES = (
    (AGING, 'return fresh || !shown;', 'return true;'),
    (AGING, 'return fresh || !shown;', 'return fresh;'),
    (AGING, 'return fresh || !shown;', 'return !shown;'),
    # (issue 104: the menus in HDR10 and in Dolby Vision were drawn and never went out until a video had been in them)
    (AGING, 'return changed ? Pass::WHOLE : Pass::NOTHING;', 'return sized ? Pass::WHOLE : Pass::NOTHING;'),
    (AGING, 'return changed ? Pass::WHOLE : Pass::NOTHING;', 'return Pass::WHOLE;'),
    (AGING, 'return sized ? Pass::REGIONS : Pass::NOTHING;', 'return changed ? Pass::WHOLE : Pass::NOTHING;'),
    (AGING, '  if (always)\n    return Pass::WHOLE;\n', ''),
    (MANAGER, '(pass != Pass::NOTHING || !part.IsEmpty()) && CService', '(pass == Pass::REGIONS || !part.IsEmpty()) && CService'),
    (MANAGER, '(pass != Pass::NOTHING || !part.IsEmpty()) && CService', 'pass != Pass::NOTHING && CService'),
    (MANAGER, 'else if (pass == Pass::WHOLE || emptied)', 'else if (pass == Pass::WHOLE)'),
    (TRACKER, '  m_fresh = true; // (Hades: TakeFresh())\n', ''),
    (TRACKER, '  if (region.IsEmpty())\n    return;\n', ''),
    (TRACKERH, 'return std::exchange(m_fresh, false);', 'return m_fresh;'),
    # (the age of the regions, which grows before the frame looks at them)
    (TRACKERH, 'return std::exchange(m_fresh, false);',
     'for (const auto& r : m_markedRegions) if (r.GetAge() == 0) return true; return false;'),
    (MANAGER, '    m_changed = m_tracker.TakeFresh(); // (Hades: ... of this frame, for each eye)\n  }\n',
     '  }\n  m_changed = m_tracker.TakeFresh();\n'),
    (REST, 'if (!plain || !taken)', 'if (!taken)'),
    (REST, 'if (!plain || !taken)', 'if (!plain)'),
    (REST, 'void Disturbed() { m_frames = 0; }', 'void Disturbed() {}'),
    (REST, 'm_frames >= FRAMES', 'm_frames >= 1'),
    (MANAGER, '  if (!visualizeDirtyRegions &&\n      CServiceBroker', '  if (CServiceBroker'),
    (MANAGER, '!=\n          DIRTYREGION_SOLVER_FILL_VIEWPORT_ALWAYS &&', '!=\n          -1 &&'),
    (FONTH, '    m_waitSince.reset(); // (Hades)\n', ''),
    (FONTH, '    if (!m_waitSince)\n', ''),
    (FONTH, 'uint64_t{now - *m_waitSince} * 60', 'uint64_t{now} * 60'),
    (FONTH, 'uint64_t{m_waitTime} * 1000', 'uint64_t{m_waitTime} * 500'),
    (FONT, 'return CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiSmartRedraw;', 'return true;'),
    (FONT, 'return CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->m_guiSmartRedraw;', 'return false;'),
    (GLES, '    m_backClearWaits = true;\n    return;', '    m_backClearWaits = true;'),
    (GLES, '    m_backClearWaits = true;\n    return;', '    return;'),
    (GLES, '  if (m_guiPassFoundNothing)\n  {\n    m_backClearWaits', '  if (true)\n  {\n    m_backClearWaits'),
    (GLES, '{\n  m_backClearWaits = false;\n  const bool isD2P', '{\n  const bool isD2P'),
    (GLESH, '    if (m_backClearWaits)\n      ClearBack();\n', ''),
    (GLESH, '    if (m_backClearWaits)\n      ClearBack();\n', '    ClearBack();\n'),
)


def cut(text, name):
    found = re.findall(r'^[\w:<> ]+[ *&]' + re.escape(name) + r'\(.*?^}$', text, re.S | re.M)
    if len(found) != 1:
        raise ValueError(f'{len(found)} of {name}')
    return found[0]


def between(text, first, last):
    if text.count(first) != 1:
        raise ValueError(f'{text.count(first)} of {first!r}')
    at = text.index(first)
    return text[at:text.index(last, at)]


def run(tree, change=None):
    texts = {name: (tree / 'xbmc' / name).read_text() for name in (AGING, TRACKER, TRACKERH, SOLVERS, REST, MANAGER, FONT, FONTH, GLES, GLESH)}
    if change:
        name, old, new = change
        if texts[name].count(old) != 1:
            raise ValueError(f'{name}: expected once: {old!r}')
        texts[name] = texts[name].replace(old, new)
    head = between(cut(texts[MANAGER], 'CGUIWindowManager::Render'), '  int bufferAge = ',
                   '  if (visualizeDirtyRegions)\n  {\n    CServiceBroker')
    services = 'CServiceBroker::GetSettingsComponent()->GetAdvancedSettings()->'
    for old, new in (('CServiceBroker::GetWinSystem()->GetGfxContext().GetStereoView()', 'g_view'), (services, 'g_settings.'),
                     ('CServiceBroker::GetWinSystem()->GetGfxContext()', '(*this)'),
                     ('CServiceBroker::GetWinSystem()', 'g_window')):
        if old not in head:
            raise ValueError(f'Render(): no {old}')
        head = head.replace(old, new)
    info = between(texts[FONTH], 'class CScrollInfo\n', '/*!\n \\ingroup textures')
    made = between(texts[FONT], 'float CScrollInfo::GetPixelsPerFrame()', '\n}\n') + '\n}\n'
    init = between(texts[FONT], 'CScrollInfo::CScrollInfo(', '\n}\n') + '\n}\n'
    init = init.replace('  std::wstring wsuffix;\n  g_charsetConverter.utf8ToW(scrollSuffix, wsuffix);\n',
                        '  const std::wstring wsuffix(scrollSuffix.begin(), scrollSuffix.end());\n')
    gles = texts[GLES].replace('CWinSystemGbmGLESContext::', 'Output::')
    composite = between(cut(gles, 'Output::CompositeGui'), 'void', '  if (!m_guiFbo.IsValid()') + '}\n'
    begin = cut(gles, 'Output::BeginGuiComposite')
    flags = [one for one in begin.split('\n') if re.match(r'  (m_guiBackDrawn|m_backClearWaits|m_guiFboDrawing|m_guiPassFoundNothing) = false;', one)]
    if len(flags) != 4:
        raise ValueError('BeginGuiComposite(): ' + '\n'.join(flags))
    files = {'render.inc': head, 'scroll.inc': info + init + made, 'update.inc': cut(texts[FONT], 'CGUIFont::UpdateScrollInfo'),
             'note.inc': between(texts[GLESH], '  void NoteVideoDrawnInRenderEx()', '\n  }\n') + '\n  }\n',
             'begin.inc': '\n'.join(flags) + '\n',
             'output.inc': cut(gles, 'Output::EndGuiComposite') + '\n' + cut(gles, 'Output::ClearBack') + '\n' + composite}
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        for name, text in files.items():
            (work / name).write_text(text)
        for name in (AGING, REST, TRACKER, TRACKERH, 'guilib/DirtyRegion.h', 'guilib/DirtyRegionSolvers.h',
                     'guilib/IDirtyRegionSolver.h'):
            (work / name).parent.mkdir(parents=True, exist_ok=True)
            (work / name).write_text(texts.get(name) or (tree / 'xbmc' / name).read_text())
        # (how the regions become what is drawn: for a change of one part that draws all of them, as it is in the source,
        # with the place of the last video in the menus; for the others each region is its own)
        tracker = work / TRACKER
        text = re.sub(r'^#include "(?:ServiceBroker|settings/.*|utils/log)\.h"\n', '', tracker.read_text(), flags=re.M)
        tracker.write_text(text.replace(cut(text, 'CDirtyRegionTracker::SelectAlgorithm'), """#include "guilib/IDirtyRegionSolver.h"
extern CRect g_lastVideo;
extern int TheAlgorithm();
void CDirtyRegionTracker::SelectAlgorithm()
{
  delete m_solver;
  m_solver = nullptr;
  if (TheAlgorithm() == DIRTYREGION_SOLVER_FILL_VIEWPORT_ON_CHANGE)
    m_solver = new CFillViewportOnChangeRegionSolver();
  else
    m_solver = new CUnionDirtyRegionSolver();
}

""" + cut(texts[SOLVERS], 'CFillViewportOnChangeRegionSolver::Solve').replace(
            'CServiceBroker::GetWinSystem()->GetGfxContext().GetViewWindow()', 'g_lastVideo') + """

void CUnionDirtyRegionSolver::Solve(const CDirtyRegionList& input, CDirtyRegionList& output)
{
  output = input;
}
"""))
        shutil.copy(Path(__file__).with_name('gui_rest.cpp'), work)
        subprocess.run(['g++', '-std=c++20', '-O1', '-w', '-fsanitize=address,undefined', '-fno-sanitize-recover=all',
                        '-I.', '-I', tree / 'xbmc', 'gui_rest.cpp', TRACKER, '-o', 'rest'], check=True, cwd=work)
        return subprocess.run([work / 'rest'], capture_output=True, text=True, timeout=60)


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
