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
     re.search(r'const int drawn = !whole\s*\? -1\s*: separate \? RenderCpuConversion\(index, &eyes\)\s*'
               r': RenderDVConversion\(index\);', render),
     'Render(): the bridge is asked for the whole frame where ConversionDrawsWhole() says so')

# A direct upload can replace neither a full-picture consumer nor an output it was not tested for.
direct = body(R, 'bool CLinuxRendererGLES::UploadStereoEyes(', '\n}\n')
need('m_dvConvert && m_currentField == FIELD_FULL && UploadStereoEyes(index, eyes)' in render and
     re.search(r'if \(!separate\)\s*#endif\s*\{\s*if \(!UploadTexture\(index\)\)', render) and
     'if (!window || (!eyes && !DVCpuPlanes(idx, layer.planes)))' in R and
     'layer.eyes = eyes;' in R and 'layer.eyes->view[parts[i].view][p]' in parts and
     'part.eyes = nullptr;' in parts and 'm_stereoUpload.Forget();' in parts,
     'both complete eyes or the normal upload, with the source view selected before the draw')
need(all(x in direct for x in ('!m_extrasIn', '!m_dvConvertSdr', '!m_sdrWideMapped', 'm_passthroughHDR',
                               '::Container::BT2020', 'buf.loaded', '!buf.doviFromCpu', 'buf.doviEnhancement',
                               'm_renderOrientation != 0', 'm_sourceWidth != 7680', 'm_sourceHeight != 2160',
                               'S::Packing::SIDE_BY_SIDE', 'gfx.GetScreenShape().Any()', 'WholeEyeAt48(')) and
     re.search(r'SubtitleBarsTick\(-1\);\s*if \(m_barsMeasured\)\s*return false;', direct) and
     direct.find('SubtitleBarsTick(-1);') < direct.find('window->UploadStereoEyes(') and
     'm_hints.dovi.dv_profile == 20 &&' in DEC and 'm_hints.dovi.dv_bl_signal_compatibility_id == 0;' in DEC and
     'halves.profile20 = m_profile20 && views[0]->data[0] != views[1]->data[0]' in DEC,
     'only decoded profile 20 eyes in SDR BT.2020, never a capture or a consumer of full luma')

cpu = body(R, 'int CLinuxRendererGLES::RenderCpuConversion(', '\n}\n')
need('if (eyes && (drawn == -1 || drawn == 0))' in cpu and
     'window->RejectStereoEyes(buffer.doviSerial);' in cpu and
     'return RenderCpuConversion(idx, nullptr);' in cpu and
     'm_stereoUpload.Reject(serial);' in WS and 'm_convStepDrawn = {};' in WS and
     re.search(r'if \(m_stereoUpload.Retried\(serial\)\)\s*frame.valid = false;', conv) and
     'if (!m_stereoPartsHeld || m_stereoRole != S::Role::NONE || !PartCopyAvailable())' in WS and
     'if (apart && halves.profile20 && m_pixelStoreKey && !unpack.Begin(true))' in R,
     'late failures retry once from CPU without charging the extra work to the quality controller')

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

# (3.1) an enhancement picture that could not be imported: its frame is drawn again, once, while it stays on the screen
keeps = body(W, 'bool CWinSystemGbmGLESContext::DVKeepsPicture(', '\n}\n')
prepared = body(W, '  if (m_dvFrame)\n  {\n    frame.tooSmall = ', '  else\n    m_dvShown = {};')
need('         !m_dvShown.lacking &&\n' in keeps, 'a frame without its residual is not kept on the screen')
need('    if (residual && enhancement && !m_dvBridge->PreparedResidual())\n'
     '      frame.lacking = std::exchange(m_dvLackingSerial, serial) != serial;\n    m_dvPrepared = frame;' in prepared,
     'a frame is without its residual once only: the second time it is kept')

print('GAP-SRC PASSED' if not fails else 'GAP-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
