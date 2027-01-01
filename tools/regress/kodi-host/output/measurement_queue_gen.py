# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Use Kodi's actual queue snapshot and both measurement submission paths."""
from pathlib import Path
import sys

tree, out = map(Path, sys.argv[1:])
player = tree / 'xbmc/cores/VideoPlayer'
render = player / 'VideoRenderers'
header = (render / 'RenderManager.h').read_text(encoding='utf-8')
manager = (render / 'RenderManager.cpp').read_text(encoding='utf-8')
decoder = (player / 'VideoPlayerVideo.cpp').read_text(encoding='utf-8')
window = (tree / 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp').read_text(encoding='utf-8')


def block(text, start, end):
    if text.count(start) != 1:
        raise ValueError(start)
    i = text.index(start)
    return text[i:text.index(end, i + len(start))]


def function(text, name):
    return block(text, name, '\n}\n') + '\n}\n'


def emit(name, value):
    (out / (name + '.inc')).write_text(value, encoding='utf-8')


emit('state', block(header, '  uint64_t m_queueBoundary = 0;', '  CSeekTrace m_seekTrace;') +
     block(header, '  void ShowVideo(bool enable);', '  /*!'))
emit('discard', function(manager, 'void CRenderManager::DiscardBuffer()') +
     function(manager, 'void CRenderManager::ShowVideo(bool enable)'))
opening = function(decoder, 'void CVideoPlayerVideo::OpenStream(CDVDStreamInfo& hint,')
emit('open', block(opening, '  m_renderManager.ShowVideo(false);', '\n}'))
rendering = function(manager, 'void CRenderManager::Render(bool clear,')
emit('ahead', block(rendering, '    // Hades: the pictures queued after the one presented now,', '#endif'))
emit('measure', ''.join(function(window, signature) for signature in (
    'void CWinSystemGbmGLESContext::DVPlusResetMeasurements(',
    'bool CWinSystemGbmGLESContext::DVPlusBeginPicture(',
    'void CWinSystemGbmGLESContext::ResetVideoMeasurements(',
    'bool CWinSystemGbmGLESContext::SceneMeasurePicture(',
    'bool CWinSystemGbmGLESContext::DVMeasurePicture(')))
