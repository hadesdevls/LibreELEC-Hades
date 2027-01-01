# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""second_prime_gen.py <kodi tree> <folder>: which of the two renderers of DRM PRIME a video gets, as the tree has it."""
from pathlib import Path
import sys

root = Path(sys.argv[1]) / 'xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender'
out = ''
for path, signature in (('RendererDRMPRIME.cpp', 'CBaseRenderer* CRendererDRMPRIME::Create(CVideoBuffer* buffer)\n'),
                        ('RendererDRMPRIME.cpp', 'bool CRendererDRMPRIME::ConfigChanged(const VideoPicture& picture)\n'),
                        ('RendererDRMPRIMEGLES.cpp', 'CBaseRenderer* CRendererDRMPRIMEGLES::Create(CVideoBuffer* buffer)\n'),
                        ('RendererDRMPRIMEGLES.cpp', 'bool CRendererDRMPRIMEGLES::CanDraw(CVideoBuffer* buffer)\n')):
    text = (root / path).read_text(encoding='utf-8')
    if text.count(signature) != 1:
        raise SystemExit('%s: %s' % (path, signature))
    start = text.index(signature)
    out += text[start:text.index('\n}\n', start) + 3] + '\n'
(Path(sys.argv[2]) / 'second_prime.inc').write_text(out, encoding='utf-8')
