# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Exercise the actual handoffs with a simulated renderer, scanout and fences."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/VideoRenderers'
out = Path(sys.argv[2])


def extract(path, signature):
    text = (root / path).read_text(encoding='utf-8')
    if text.count(signature) != 1:
        raise ValueError(signature)
    start = text.index(signature)
    return text[start:text.index('\n}\n', start) + 3]


service = 'HadesScopesService.cpp'
(out / 'delivery.inc').write_text(extract(service, 'void CountForCommit()\n') +
                                  extract(service, 'void Delivered(bool accepted)\n'),
                                  encoding='utf-8')
(out / 'advance.inc').write_text(extract('HwDecRender/RendererVAAPIGLES.cpp',
                                         'void CRendererVAAPIGLES::MeasureAhead(int idx)\n'),
                                 encoding='utf-8')

(out / 'scene.inc').write_text(
    extract('../../../windowing/gbm/WinSystemGbmGLESContext.cpp',
            'bool CWinSystemGbmGLESContext::SceneMeasureReady()\n') +
    extract('../../../windowing/gbm/WinSystemGbmGLESContext.cpp',
            'bool CWinSystemGbmGLESContext::SceneMeasurePicture(const CDVBridgeGLES::Layer& layer,\n'
            '                                                   bool atDraw)\n'),
    encoding='utf-8')

(out / 'hold.inc').write_text('namespace HADES_SCOPES {\n' +
                              extract(service, 'bool IsCurrentVideo(const Shown& shown)\n') +
                              '}\n' +
                              extract('../../../dialogs/GUIDialogHadesScopes.cpp',
                                      'void CGUIDialogHadesScopes::Hold()\n') +
                              extract('../../../dialogs/GUIDialogHadesScopes.cpp',
                                      'bool CGUIDialogHadesScopes::NextReading()\n') +
                              extract('../../../dialogs/GUIDialogHadesScopes.cpp',
                                      'void CGUIDialogHadesScopes::DropReadings()\n') +
                              extract('../../../dialogs/GUIDialogHadesScopes.cpp',
                                      'bool CGUIDialogHadesScopes::HoldReading(int64_t length)\n'),
                              encoding='utf-8')
