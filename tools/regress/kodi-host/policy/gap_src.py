#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# gap_src.py <Kodi tree>: where the reconstruction of a Dolby Vision video is given up, in the source (1.3.1), what
# gap_policy_test.cpp cannot run: the window returns DVBRIDGE::CONVERSION_NOT_ASKED where nothing was to be drawn into
# it (no part of the picture in it, a capture's framebuffer, a 3D picture with no part in it) and RenderStereoParts()
# gives what a view returned; the renderer counts with DVBRIDGE::ConversionGiveUpCount and asks the bridge for the
# whole frame where DVBRIDGE::ConversionDrawsWhole() says so; a bridge that cannot be set up stops a video whose base
# layer is no picture at once, with the cause GPU; the three callers where the output did not take the signalling
# give the cause OUTPUT; the line and the notification take the cause; the two new strings are in Kodi's English and
# in Estuary's English and Spanish (es_es, es_ar, es_mx), with the same English. Prints FAIL lines and GAP-SRC PASSED
# or FAILED (n) last.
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


def body(text, start, end):
    a = text.find(start)
    if a < 0:
        return ''
    b = text.find(end, a)
    return text[a:b if b > 0 else len(text)]


W = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
WS = read('xbmc/windowing/gbm/WinSystemGbmGLESStereo.cpp')
R = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
DEC = read('xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp')

conv = body(W, 'int CWinSystemGbmGLESContext::RenderDVConversion(',
            'CDVBridgeGLES* CWinSystemGbmGLESContext::ConversionBridge(')
need(re.search(r'if \(!place\.valid\)\n\s*return DVBRIDGE::CONVERSION_NOT_ASKED;', conv),
     'RenderDVConversion(): no part of the picture in the window returns CONVERSION_NOT_ASKED')
need(re.search(r'if \(target != static_cast<GLint>\(KODI::RENDERING::OutputFramebuffer\(\)\)\)\n'
               r'\s*return DVBRIDGE::CONVERSION_NOT_ASKED;', conv),
     "RenderDVConversion(): a framebuffer that is not the window's (a capture) returns CONVERSION_NOT_ASKED")
parts = body(WS, 'int CWinSystemGbmGLESContext::RenderStereoParts(', '\n}\n')
need(re.search(r'if \(count == 0\)\n\s*return DVBRIDGE::CONVERSION_NOT_ASKED;', parts) and
     re.search(r'if \(drawn < 0\)\n\s*\{\n\s*result = drawn;', parts),
     'RenderStereoParts(): no part in the window returns CONVERSION_NOT_ASKED, and a view gives what it returned')

render = body(R, 'bool CLinuxRendererGLES::Render(unsigned int flags, int index)', '\n}\n')
need('m_dvConvertGiveUp.Drawn(drawn, m_buffers[index].doviSerial)' in render and 'm_dvConvertFailures' not in R,
     'Render(): the count is DVBRIDGE::ConversionGiveUpCount, given what RenderDVConversion() returned')
need(re.search(r'const bool whole = DVBRIDGE::ConversionDrawsWhole\(m_currentField != FIELD_FULL,\s*'
               r'm_buffers\[index\]\.doviBaseIsPicture\);', render) and
     'const int drawn = whole ? RenderDVConversion(index) : -1;' in render,
     'Render(): the bridge is asked for the whole frame where ConversionDrawsWhole() says so')

setup = body(conv, 'if (!ConversionBridge(true))', 'return -1;')
need('DVBRIDGE::ConversionGivenUpOf(g_dvStreamProfile, g_dvStreamCompatibility)' in setup and
     'DisableDVConversion(m_dvConvertWhy.c_str(), DVBRIDGE::ConversionGiveUpCause::GPU);' in setup,
     'RenderDVConversion(): a bridge that cannot be set up stops a video whose base layer is no picture at once (GPU)')
refuse = body(W, 'void CWinSystemGbmGLESContext::RefuseDVConversionHdr10(', '\n}\n')
need(re.search(r'ConversionFailed\("the output took HDR signalling for a picture mapped to SDR",\s*'
               r'DVBRIDGE::ConversionGiveUpCause::OUTPUT\);', R) and
     re.search(r'"for SDR",\s*DVBRIDGE::ConversionGiveUpCause::OUTPUT\);', DEC) and
     'DisableDVConversion(reason, DVBRIDGE::ConversionGiveUpCause::OUTPUT);' in refuse,
     'the output did not take the signalling: Configure(), the decoder and RefuseDVConversionHdr10() give OUTPUT')
disable = body(W, 'void CWinSystemGbmGLESContext::DisableDVConversion(', '\n}\n')
need('DVBRIDGE::ConversionGiveUpCauseText(cause)' in disable and
     'DVBRIDGE::ConversionStoppedTextOf(cause)' in disable and 'GetHadesString(63841' not in W,
     'DisableDVConversion(): the line and the notification say the cause')

# the strings
PO = {
    'kodi': 'addons/resource.language.en_gb/resources/strings.po',
    'en_gb': 'addons/skin.estuary/language/resource.language.en_gb/strings.po',
    'es_es': 'addons/skin.estuary/language/resource.language.es_es/strings.po',
    'es_ar': 'addons/skin.estuary/language/resource.language.es_ar/strings.po',
    'es_mx': 'addons/skin.estuary/language/resource.language.es_mx/strings.po',
}


def entry(text, sid):
    m = re.search(r'msgctxt "#%d"\nmsgid "(.*)"\nmsgstr "(.*)"\n' % sid, text)
    return (m.group(1), m.group(2)) if m else None


texts = {k: read(v) for k, v in PO.items()}
for kodi, estuary in ((63842, 55842), (63843, 55843)):
    k = entry(texts['kodi'], kodi)
    ok = k is not None and k[0].startswith('This Dolby Vision video was stopped: ') and k[1] == ''
    e = entry(texts['en_gb'], estuary)
    ok = ok and e is not None and e[0] == k[0] and e[1] == ''
    for lang in ('es_es', 'es_ar', 'es_mx'):
        s = entry(texts[lang], estuary)
        ok = ok and s is not None and s[0] == k[0] and s[1].startswith('Este v') and 'Dolby Vision' in s[1]
    need(ok, 'string %d (Estuary %d): English in Kodi and Estuary, the same, and translated in es_es, es_ar, es_mx'
         % (kodi, estuary))

print('GAP-SRC PASSED' if not fails else 'GAP-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
