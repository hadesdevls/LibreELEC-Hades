#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades

"""adaptcolour_gen.py <kodi tree> <dir>: what adaptcolour_test.cpp runs, as the tree has it."""
from pathlib import Path
import sys

xbmc, out = Path(sys.argv[1]) / 'xbmc', Path(sys.argv[2])
player = xbmc / 'cores/VideoPlayer'
context = (xbmc / 'windowing/gbm/WinSystemGbmGLESContext.cpp').read_text()
gles = (player / 'VideoRenderers/LinuxRendererGLES.cpp').read_text()
bridge = (player / 'VideoRenderers/DVBridgeGLES.cpp').read_text()
codec = (player / 'DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp').read_text()


def between(source, first, last, more=''):
    start = source.index(first)
    return source[start:source.index(last, start + len(first))] + more


def method(source, signature):
    return between(source, signature, '\n}', '\n}\n')


W = 'CWinSystemGbmGLESContext::'
window = (method(context, 'HDR10_ADAPT::CState::Snapshot ' + W + 'Hdr10AdaptDecide(') +
          method(context, 'bool ' + W + 'Hdr10AdaptWanted(')).replace(W, '')
window += ('void PlayerInformation(std::map<std::string, std::string>& info)\n{\n'
           '  const auto now = std::chrono::steady_clock::now();\n' +
           between(context, '  info["hades.out.adapt"] = "";', '\n  }\n', '\n  }\n}\n'))
(out / 'window.inc').write_text(window)
(out / 'adapted.inc').write_text(method(bridge, 'bool CDVBridgeGLES::ConversionOutputAdapted('))
(out / 'configure.inc').write_text(between(gles, '  bool adapt = !convert && !plain', '  plain = plain || adapt;'))
(out / 'codec.inc').write_text(
    between(codec, '  pVideoPicture->hdrType = KODI::UTILS::HdrTypeOfPicture(', '#if defined(TARGET_DARWIN_TVOS)') +
    between(codec, '  pVideoPicture->doviBaseTransfer =\n', ';', ';\n'))
