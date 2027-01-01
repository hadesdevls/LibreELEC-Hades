# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# sdrwide_src.py <Kodi tree>: in the source (the window system needs a display), that SDR in a wide container is the
# composite's of DCI-P3 as well as of BT.2020 (1.3, point 36): the GUI composite made for SDR_P3_D65 is one of SDR in a
# wide container (CGuiCompositeShaderGLES::IsSdrWide(), set by CreateLUTs() for both), and the window system takes its
# flag from it, not from the transfer SDR_BT2020 alone. It was: with DCI-P3, IsHdrComposite() said HDR (PQ graphics
# over SDR, unconverted), IsSdrWide() said no (the renderer ended SDR in the container: CheckVideoParameters()), and
# SetSdrWide(nullptr) could not turn the composite off. Prints FAIL lines and SDRWIDE-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


w = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
s = read('xbmc/rendering/gles/GuiCompositeShaderGLES.cpp')
sets = re.findall(r'm_compositeSdrWide\s*=\s*([^;]+);', w)
need(sets, 'the window system sets its flag of SDR in a wide container')
need(all(x.strip() in ('false', 'm_compositeShader->IsSdrWide()') for x in sets),
     'the flag is the composite\'s (IsSdrWide()), never the transfer SDR_BT2020 alone: ' + '; '.join(sets))
need(re.search(r'\bsdrWide\s*=\s*[^;]*\bSDR_P3_D65\b', s) is not None,
     'the composite made for SDR_P3_D65 is one of SDR in a wide container (CreateLUTs())')
need(re.search(r'IsHdrComposite\(\) const override \{ return m_guiCompositing && !m_compositeSdrWide( && !m_menusDrawing)?; \}',
               read('xbmc/windowing/gbm/WinSystemGbmGLESContext.h')) is not None,
     'IsHdrComposite() is the composite that is not of SDR in a wide container')
print('SDRWIDE-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
