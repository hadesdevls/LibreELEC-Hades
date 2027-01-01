#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""How the GUI that goes over the video is drawn, all of it, a part or nothing, as the tree has it. usage: room_part_gen.py <kodi> <out folder>"""
from pathlib import Path
import sys

root, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])
manager = (root / 'guilib/GUIWindowManager.cpp').read_text(encoding='utf-8')
header = (root / 'guilib/GUIWindowManager.h').read_text(encoding='utf-8')
system = (root / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')


def between(text, first, last):
    if text.count(first) != 1:
        raise ValueError('%d of %s' % (text.count(first), first))
    start = text.index(first)
    return text[start:text.index(last, start) + len(last)]


def line(text, part):
    found = [one for one in text.split('\n') if part in one]
    if len(found) != 1:
        raise ValueError('%d lines of %s' % (len(found), part))
    return found[0] + '\n'


begin = between(system, 'bool CWinSystemGbmGLESContext::BeginGuiComposite(bool guiWillRender)\n', '\n}\n')
end = between(system, 'void CWinSystemGbmGLESContext::EndGuiComposite()\n', '\n}\n')
(out / 'members.inc').write_text(
    between(header, '  CRect OnlyThisPart() const', '\n') + between(header, '  bool m_markedSinceProcess{', '\n') +
    between(header, '  CRect m_partChanged;', '\n') + between(header, '  bool m_moreChanged{', '\n'), encoding='utf-8')
(out / 'manager.inc').write_text(
    'void CGUIWindowManager::ProcessEnds()\n{\n' +
    between(manager, '  // Hades: ... and what moves by itself', '    m_tracker.MarkDirtyRegion(itr);\n') + '}\n\n' +
    between(manager, 'void CGUIWindowManager::MarkDirty(const CRect& rect)\n', '\n}\n') +
    between(manager, 'void CGUIWindowManager::RenderFilm() const\n', '\n}\n') +
    between(manager, 'bool CGUIWindowManager::Render()\n', '\n}\n'), encoding='utf-8')
(out / 'system.inc').write_text(
    'void Screen::Begin(bool guiWillRender)\n{\n' +
    ''.join(line(begin, part) for part in ('m_guiFboDrawing = false;', 'm_guiPart = {};', 'm_guiPassDrew = false;',
                                           'm_guiPassFoundNothing = false;', 'm_guiWillRender = guiWillRender;',
                                           '  m_guiReusing = false;')) +
    '  if (m_guiFboWidth != width)\n  {\n    m_guiFboWidth = width;\n' +
    between(begin, '    m_guiFboClean = false; // fresh FBO', 'GetWindowManager().MarkDirty();\n') +
    '  }\n  if (!guiWillRender)\n  {\n' + line(begin, 'm_guiReusing = GuiPassReusable();') + '    return;\n  }\n' +
    between(begin, '#ifdef HAVE_DVBRIDGE\n  // Hades: ... or all of it but one part', '#endif\n') +
    between(begin, '  if (!m_guiFbo.BeginRender())\n    return failed();\n', '#endif\n').replace('return failed();', 'return;') +
    '}\n\n' +
    between(system, 'bool CWinSystemGbmGLESContext::GuiPassDraws()\n', '\n}\n').replace('CWinSystemGbmGLESContext', 'Screen') +
    '\n' + between(end, 'void CWinSystemGbmGLESContext::EndGuiComposite()\n', '  if (m_guiWillRender)\n    m_guiFbo.EndRender();\n')
    .replace('CWinSystemGbmGLESContext::EndGuiComposite', 'Screen::Ends') +
    line(end, 'm_guiBackDrawn = !m_guiWillRender;') + '}\n\n' +
    between(system, 'void CWinSystemGbmGLESContext::CompositeGui()\n', '  else if (m_guiFboClean)\n  {\n    return;\n  }\n').replace(
        'CWinSystemGbmGLESContext', 'Screen') +
    '  composited = true;\n}\n', encoding='utf-8')
