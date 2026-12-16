#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# upscaledv_src.py <Kodi tree>: (2.0) the upscalers with Dolby Vision that the bridge rebuilds as HDR10 or SDR, in the
# source, what the bridge's test (upscaledv_test.c of tools/regress/dvbridge) cannot run: the renderer asks the bridge
# for the upscaler of such a video (not Kodi's own way of drawing it), only with the composer of ETSI GS CCM 001 (with
# libplacebo's reshaping its shaders would read the luma of the base layer) and only with the upscalers that the
# bridge takes for Dolby Vision (dvbridge_upscale_for_dolby_vision()), for a video that counts as animation only with
# those that it takes for Dolby Vision animation (dvbridge_upscale_for_dolby_vision_animation(): FSRCNNX x2 16-0-4-1
# alone, as measured on animation), and asks again when that changes; the window
# hands the bridge the upscaler of the video for each such picture, turns it off for the rest of the video where a
# picture was not composed by that composer or its shaders failed, keeps the step-down of the conversion from lowering
# the fidelity while it draws (its pictures are timed as the upscaler's) and begins the step-down again once it is off.
# (2.0, V11) And for native Dolby Vision (upscalesrc_test.c of tools/regress/dvbridge for the bridge): the renderer
# asks for the upscaler of the video only where the bridge takes it for Dolby Vision (for animation, for Dolby Vision
# animation), never for HDR sent over the
# tunnel of Dolby Vision nor for 3D, and says that it is native; the window hands the native bridge that upscaler for
# each picture and draws with it only a picture drawn larger than it is (the part of it that is shown); a picture that
# the composer did not compose, or shaders that failed, turn it off for the video; while it draws, the frames are
# drawn at level 0 and neither the step-down nor the levels of the frames with GUI elements take a level or a time
# from them, and their GPU time is the upscaler's, which is turned off where it takes too long.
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
need(re.search(r'else if \(WantsDVConversion\(picture\) &&\n\s*KODI::UPSCALER::PlayingAnimation\(\)\.load\(std::memory_order_relaxed\) &&\n'
               r'\s*!dvbridge_upscale_for_dolby_vision_animation\(method\)\)\n\s*no = "', wm) is not None,
     'nor, for a video that counts as animation, with one that the bridge does not take for Dolby Vision animation')
need(re.search(r'static inline bool dvbridge_upscale_for_dolby_vision_animation\(int method\)\n\{\n'
               r'\s*return method == DVBRIDGE_UPSCALE_FSRCNNX16;\n\}', read('tools/dvbridge/dvbridge_upscale.h'))
     is not None, 'the upscalers for Dolby Vision animation: FSRCNNX x2 16-0-4-1 alone, as measured on animation')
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

# (2.0, V11) native Dolby Vision
wn = body(lr, 'bool CLinuxRendererGLES::WantsNativeUpscale(')
need(re.search(r'else if \(!dvbridge_upscale_for_dolby_vision\(method\)\)\n\s*no = "', wn) is not None,
     'native: only an upscaler that the bridge takes for Dolby Vision')
need(re.search(r'else if \(KODI::UPSCALER::PlayingAnimation\(\)\.load\(std::memory_order_relaxed\) &&\n'
               r'\s*!dvbridge_upscale_for_dolby_vision_animation\(method\)\)\n\s*no = "', wn) is not None,
     'native: for a video that counts as animation, only one that the bridge takes for Dolby Vision animation')
need(re.search(r'if \(!window \|\| !window->UpscalerUsable\(\)\)\n\s*no = "', wn) is not None and
     re.search(r'else if \(m_hdr10Tunnel\)\n\s*no = "', wn) is not None and
     re.search(r'else if \(!picture\.stereoMode\.empty\(\) && picture\.stereoMode != "mono"\)\n\s*no = "', wn)
     is not None,
     'native: none where it failed or was too slow, for HDR sent over the tunnel of Dolby Vision, nor for 3D')
nb = cf.find('    if (m_hdrFboActive)\n')
need(nb >= 0 and 'const bool nativeUp = WantsNativeUpscale(picture, &nativeWhy);' in cf[nb:nb + 1200] and
     re.search(r'window->TakeUpscaler\(nativeUp \? method : KODI::UPSCALER::OFF, method, from, picture, false, false,'
               r'\s*nativeWhy, !m_hdr10Tunnel, true\);', cf[nb:nb + 1200]) is not None,
     'native: Configure() asks for it for native output (none else), and says that it is native Dolby Vision')
rd = body(w, 'bool CWinSystemGbmGLESContext::RenderDVBridge(')
nu = rd.find('const int upMethod = NativeUpscaler();')
need(0 <= nu < rd.find('m_dvBridge->SetStepLevel(m_dvStepLevel);') and
     re.search(r'KODI::UPSCALER::ShadersRun\(\s*upMethod,\s*upView \? geometry\.view\[2\] - geometry\.view\[0\]',
               rd) is not None and
     'UpscalerUsable() && m_upscaleNative.load(std::memory_order_relaxed)' in body(w, 'int CWinSystemGbmGLESContext::NativeUpscaler('),
     'native: each picture drawn with the upscaler of the video where it is drawn larger than it is (the part shown), '
     'or with none')
need(re.search(r'if \(upscaling && m_dvBridge->UpscalerUncomposed\(\)\)\n\s*DisableUpscaler\(', rd) is not None and
     re.search(r'else if \(upscaling && m_dvBridge->UpscalerFailed\(\)\)\n\s*DisableUpscaler\(', rd) is not None and
     rd.find('UpscalerUncomposed()') > rd.find('LutDrawn(m_dvFrame,'),
     'native: a picture not composed by the composer, or shaders that failed, turn it off for the rest of the video')
need(re.search(r'if \(upscaling && m_dvStepForced < 0 && m_dvStepAuto\)\n\s*m_dvStepLevel = 0;', rd) is not None and
     'if (guiFrame && !upscaling && m_dvStepForced < 0 && m_dvStepAuto && foreseen != 0)' in rd and
     'm_dvBridge->SetGuiLevel(guiFrame && !upscaling && m_dvStepForced < 0' in rd,
     'native: while it draws, the frames at level 0 (a level that the settings force kept), none of the GUI')
need('const bool measured = overlayFree && !still && !upscaling;' in rd and
     'const bool guiMeasured = guiFrame && !still && !reused && !upscaling && guiTop > 0;' in rd and
     'guiFrame && !still && !reused && !upscaling && !guiMeasured && CDVGuiStep::Applies(' in rd,
     'native: while it draws, neither the step-down nor the levels of the frames with GUI elements measure its frames')
need('upscaling && m_dvFrame);' in rd and
     re.search(r'\+\+\(m_dvFrame \? m_upscaleStats\.mapped : m_upscaleStats\.notMapped\);\n\s*UpscaleStatsLog\(false\);',
               rd) is not None and
     re.search(r'if \(timer\.upscaled\)\n\s*\{\n\s*\+\+m_upscaleStats\.timed;',
               body(w, 'void CWinSystemGbmGLESContext::DVGpuTimerCollect(')) is not None,
     'native: its frames timed as the upscaler\'s, which is turned off where they take too long')

print('UPSCALEDV-SRC PASSED' if not fails else 'UPSCALEDV-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
