# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Kodi's own functions around the active area of a film that has none (videoscreen.hadesdvl5form at 5), for
filmarea_test.cpp, and whether RenderDVBridge() calls them where they must be."""
from pathlib import Path
import sys

tree, out = map(Path, sys.argv[1:])
window = (tree / 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')


def block(text, start, end):
    if text.count(start) != 1:
        raise ValueError(start)
    i = text.index(start)
    return text[i:text.index(end, i + len(start)) + len(end)]


def function(name):
    return block(window, name, '\n}\n')


C = 'CWinSystemGbmGLESContext::'
(out / 'filmarea.inc').write_text(
    function('bool ' + C + 'DVDarkBarsAsked(') +
    'namespace\n{\n' + block(window, 'bool BarsOfMetadata(', '\n}\n') + '}\n' +
    function('void ' + C + 'DVDarkBars(') + function('bool ' + C + 'DVFilmArea(') +
    function('void ' + C + 'DVDarkBarsMeasure('), encoding='utf-8')

render = function('bool ' + C + 'RenderDVBridge(')
at = [render.find(s) for s in ('m_dvBridge->Seeked();', 'DVFilmArea(layer, metadata, measuredPicture || hdr10Plus != 0 || m_dvMenus)',
                               'm_dvBridge->StepLevels(', '!bars && !filmBars &&', 'DVDarkBarsMeasure(layer, &metadata, llBlack,')]
drawn = min(render.find(s) for s in ('m_dvBridge->Warm(', 'DVKeepsPicture(', 'PrepareHardware('))
order = -1 not in at and at == sorted(at) and at[1] < drawn < at[4]
(out / 'order.inc').write_text('constexpr bool ORDER = %s;\n' % ('true' if order else 'false'), encoding='utf-8')
