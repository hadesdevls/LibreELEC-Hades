#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""How a picture subtitle made of two copies is taken apart, cut out of CDVDOverlayCodecFFmpeg::GetOverlay(), and how
its size is changed, out of CRenderer::GetRenderState(), for stereopair_test.cpp."""
import sys
from pathlib import Path

tree, out = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer', Path(sys.argv[2])
codec = (tree / 'DVDCodecs/Overlay/DVDOverlayCodecFFmpeg.cpp').read_text(encoding='utf-8')
renderer = (tree / 'VideoRenderers/OverlayRenderer.cpp').read_text(encoding='utf-8')


def cut(text, start, end):
    assert text.count(start) == 1, start
    i = text.index(start)
    return text[i:text.index(end, i)]


crop = cut(codec, 'std::shared_ptr<CDVDOverlayImage> CropStereoView(', '} // unnamed namespace')
take = cut(codec, '    const BitmapStereoLayout layout =\n', '    m_SubtitleIndex++;\n\n    return overlay;\n')
content = cut(renderer, 'CRect CRenderer::GetContentRect(', 'void CRenderer::RepositionBitmapSubtitles(')
zoom = cut(renderer, '  if (o->m_isBitmapSubtitle && m_bitmapZoomPerc != 100 && IsLineOfText())\n',
           "  // Hades: (the window of a disc's commentary")
assert renderer.count('r->m_halfOfPair = o.m_halfOfPair;') == 1
(out / 'stereopair_codec.h').write_text(
    crop + 'std::shared_ptr<CDVDOverlay> Codec::Take(std::shared_ptr<CDVDOverlayImage> overlay)\n{\n  {\n' + take +
    '    return overlay;\n  }\n}\n', encoding='utf-8')
(out / 'stereopair_zoom.h').write_text(
    content + 'void CRenderer::Zoom(COverlay* o, SRenderState& state)\n{\n' + zoom + '}\n', encoding='utf-8')
print('ok')
