#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# upscaledv_src.py <Kodi tree>: (2.0) the upscalers with Dolby Vision that the bridge rebuilds as HDR10 or SDR, in the
# source, what the bridge's test (upscaledv_test.c of tools/regress/dvbridge) cannot run: the renderer asks the bridge
# for the upscaler of such a video (not Kodi's own way of drawing it), only with the composer of ETSI GS CCM 001 (with
# libplacebo's reshaping its shaders would read the luma of the base layer) and only with the upscalers that the
# bridge takes for Dolby Vision (dvbridge_upscale_for_dolby_vision()), and asks again when that changes; the window
# hands the bridge the upscaler of the video for each such picture, turns it off for the rest of the video where a
# picture was not composed by that composer or its shaders failed, keeps the step-down of the conversion from lowering
# the fidelity while it draws (its pictures are timed as the upscaler's) and begins the step-down again once it is off.
# Prints FAIL lines and UPSCALEDV-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


lr = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
wu = body(lr, 'bool CLinuxRendererGLES::WantsUpscale(')
need(re.search(r'else if \(WantsDVConversion\(picture\) \|\| WantsPlainMapping\(picture\) \|\| '
               r'WantsHdr10Adapt\(picture\)\)\n\s*no = nullptr;', wu) is not None,
     'Kodi does not draw Dolby Vision rebuilt by the bridge with the upscaler itself, and gives no reason: the bridge does')
wm = body(lr, 'bool CLinuxRendererGLES::WantsMappedUpscale(')
need(re.search(r'else if \(WantsDVConversion\(picture\) && !window->ConversionComposesCCM\(\)\)\n\s*no = "', wm)
     is not None, 'the bridge is not asked for it where libplacebo\'s reshaping composes the picture')
need(re.search(r'else if \(WantsDVConversion\(picture\) && !dvbridge_upscale_for_dolby_vision\(method\)\)\n\s*no = "',
               wm) is not None, 'nor with an upscaler that the bridge does not take for Dolby Vision')
cf = body(lr, 'bool CLinuxRendererGLES::Configure(')
need('const bool mappedUp = (plain || convert) && WantsMappedUpscale(picture, &upscaleWhy);' in cf and
     re.search(r'dvWindow->TakeUpscaler\([^;]*upscaleWhy, convert\);', cf, re.S) is not None,
     'Configure() asks for it for a video that the bridge rebuilds, and says that it is Dolby Vision')
cc = body(lr, 'bool CLinuxRendererGLES::DVBridgeConfigChanged(')
need('((m_plainMap || m_dvConvert) && WantsMappedUpscale(picture) != m_upscaleMappedAsked)' in cc,
     'the renderer is configured again when the answer changes during such a video')

w = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
rc = body(w, 'int CWinSystemGbmGLESContext::RenderDVConversion(')
bu = rc.find('  BridgeUpscaler();\n')
pc = rc.find('m_dvConvertBridge->PrepareConversion(')
need(0 <= bu < pc and 'const bool upscaling = m_upscaleMethod.load(std::memory_order_relaxed) != 0;' in rc,
     'each picture of the conversion is drawn with the upscaler of the video, or with none')
need(re.search(r'if \(upscaling && m_dvConvertBridge->UpscalerUncomposed\(\)\)\n\s*DisableUpscaler\(', rc) is not None
     and re.search(r'else if \(upscaling && m_dvConvertBridge->UpscalerFailed\(\)\)\n\s*DisableUpscaler\(', rc)
     is not None and rc.find('UpscalerUncomposed()') > pc,
     'a picture not composed by the composer, or shaders that failed, turn it off for the rest of the video')
need(re.search(r'if \(upscaling && m_convStep\.Measuring\(\)\)\n\s*stepLevel = 0;', rc) is not None and
     'm_convStepDrawn = upscaling ? CDVConvertStep::Frame() : frame;' in rc and
     'if (m_convUpscaled && !upscaling)\n    m_convStep.Restart();' in rc,
     'the step-down neither lowers the fidelity nor counts the pictures while it draws, and begins again after it')
need(rc.count('Hdr10AdaptTimerMark(false);') == 2 and rc.count('UpscaleStatsLog(false);') == 2 and
     'Hdr10AdaptTimerCollect(m_upscaleStats);' in rc,
     'its pictures are timed as the upscaler\'s, which is turned off where they take too long')
need('return ConversionComposerCCM();' in body(w, 'bool CWinSystemGbmGLESContext::ConversionComposesCCM() const'),
     'the composer asked of the renderer is the one the conversion uses')
bg = read('xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.h')
need(re.search(r'bool UpscalerUncomposed\(\) const\n\s*\{\n\s*return m_renderer && '
               r'dvbridge_render_upscaler_uncomposed\(m_renderer\);', bg) is not None,
     'the bridge says when a picture was not composed so')

print('UPSCALEDV-SRC PASSED' if not fails else 'UPSCALEDV-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
