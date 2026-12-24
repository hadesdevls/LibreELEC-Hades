#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""limited_range_src.py <kodi tree>: in the source, that all that makes a limited range takes the codes of the depth of
its output (utils/LimitedRange.h, limited_range_test.cpp):

- the shaders of the GUI have no range of their own, only the names that LIMITED_RANGE::Defines() gives them;
- the GUI's shaders and its composite are made for the bits of the output, and again when those change;
- the video's matrix, the range after its conversion and the 3D LUT have the bits of the shader that draws;
- the copies of the Dolby Vision bridge, a screenshot and the scopes have those of the output;
- the bits of a floating-point window are those of its link;
- a photo is drawn with the shader of the GUI and has no range of its own.
Prints LIMITED-RANGE-SRC PASSED, or a line FAIL: for each thing that is not so.
"""
import os
import re
import sys

K = sys.argv[1]
fails = []


def read(rel):
    try:
        return open(os.path.join(K, rel), encoding='utf-8').read()
    except OSError:
        return ''


def want(ok, what):
    if not ok:
        fails.append(what)


V = 'xbmc/cores/VideoPlayer/VideoRenderers/'
S = 'system/shaders/GLES/2.0/'
named = 0
for name in sorted(os.listdir(os.path.join(K, S))):
    code = re.sub(r'//[^\n]*|/\*.*?\*/', '', read(S + name), flags=re.S)
    if 'KODI_LIMITED_RANGE' not in code:
        continue
    named += 'KODI_LIMITED_SCALE' in code and 'KODI_LIMITED_BLACK' in code
    want(not re.search(r'(235|219|16|940|876|64)\.0\s*[-)]*\s*(16\.0\)\s*)?/\s*(255|1023)\.0', code),
         name + ' has a limited range of its own')
want(named == 13, '%d shaders of the GUI have the limited range by name, not 13' % named)

gles = read('xbmc/rendering/gles/RenderSystemGLES.cpp')
want('m_limitedCodeBits != codeBits' in gles and 'LIMITED_RANGE::Defines(m_limitedCodeBits)' in gles,
     "the GUI's shaders are not made for the bits of the output")
ctx = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
want('LIMITED_RANGE::Defines(m_compositeCodeBits)' in ctx and
     'if (m_compositeShader && m_compositeCodeBits != CompositeCodeBits())' in ctx,
     "the GUI's composite is not made for the bits of the output")
want('GuiCompositeClearBlack(m_compositeCodeBits, isD2P)' in ctx, 'the black under the composite is not that of its bits')
calls = re.findall(r'SetConversionTarget\(([^;]*)\);', ctx)
# (3.0) an upscaled SDR video that goes out in HDR10 is copied into its framebuffer of 10 bits in full range, whose
# conversion into the window has the bits of the output (the composite's, above)
own = [c for c in calls if c == 'into, limited, sdrAsHdr10 ? 10 : GetOutputCodeBits()']
want(len(own) == 1 and 'const bool limited = !sdrAsHdr10 && UseLimitedColor();' in ctx,
     'the copy of an upscaled picture does not have the range and the bits of where it goes')
want(len(calls) == 3 and all(re.search(r'UseLimitedColor\(\),\s*GetOutputCodeBits\(\)(?:,|$)', c) for c in calls if c not in own),
     'a copy of the Dolby Vision bridge does not have the bits of the output')
bits = ctx[ctx.find('int CWinSystemGbmGLESContext::GetOutputCodeBits() const'):]
bits = bits[:bits.find('\n}\n')]
want('m_outNvidiaBpc.load()' in bits and 'HasFloatOutput()' in bits, 'a floating-point window does not have the bits of its link')

yuv = read(V + 'VideoShaders/YUV2RGBShaderGLES.cpp')
want('.SetDestinationBitDepth(m_convertFullRange ? 8 : CodeBits())' in yuv, "the video's matrix does not have the bits of its shader")
want('limitedAfter ? KODI::UTILS::LIMITED_RANGE::Of(CodeBits())' in yuv,
     'the range after the conversion does not have the bits of its shader')
want('LIMITED_RANGE::Of(m_codeBits)' in read(V + 'VideoShaders/Lut3dGLES.cpp'), 'the 3D LUT does not have the bits it is told')
linux = read(V + 'LinuxRendererGLES.cpp')
for f in ('RenderSinglePass', 'RenderToFBO'):
    i = linux.find('void CLinuxRendererGLES::%s(' % f)
    b = linux[i:linux.find('\n}\n', i)]
    want(0 <= b.find('m_lut3d.SetCodeBits(pYUVShader->CodeBits());') < b.find('pYUVShader->Enable()'),
         f + '() does not tell the 3D LUT the bits of its shader')
want('.rangeBits = winSystem.GetOutputCodeBits();' in read('xbmc/rendering/capture/CaptureMetadata.cpp'),
     'a screenshot does not have the bits of the output')
want('s.limitedBits = color.rangeBits;' in read(V + 'HadesScopesService.cpp'), 'the scopes do not have the bits of the output')
want('LIMITED_RANGE::Of(winSystem->GetOutputCodeBits())' in read(V + 'HwDecRender/RendererDRMPRIMEGLES.cpp'),
     'the black under a hardware-decoded picture does not have the bits of the output')
want('UseLimitedColor' not in read('xbmc/pictures/SlideShowPictureGLES.cpp') and
     'EnableGUIShader(' in read('xbmc/pictures/SlideShowPictureGLES.cpp'),
     'a photo has the limited range before the shader of the GUI, which makes it again')

for f in fails:
    print('FAIL: ' + f)
if not fails:
    print('LIMITED-RANGE-SRC PASSED')
sys.exit(1 if fails else 0)
