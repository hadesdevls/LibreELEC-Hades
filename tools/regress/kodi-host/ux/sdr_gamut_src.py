# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# sdr_gamut_src.py <Kodi tree>: in the source (the renderer and the window system need a display), how an SDR video
# goes out in the gamut that "SDR videos: gamut of the output" asks for (videoscreen.hadessdrgamut; for a projector
# kept in one picture mode, curttard and JonnyVee on the forum): the setting (BT.709 by default, BT.2020; "Keep the
# wide colours of SDR videos" greyed out at BT.2020, where such a video goes out as it is anyway), what the window
# system answers (SdrVideoContainer(): the setting and the same facts as HDR mapped to SDR), the renderer drawing the
# video into that container and keeping it only while the video is SDR, the shaders converting it with BT.1886's
# exponent on both sides (as the GUI over it), and the Signal row of the player information saying the gamut.
# Prints FAIL lines and SDR-GAMUT-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(p):
    return open(os.path.join(K, p), encoding='utf-8').read()


# the setting
root = ET.fromstring(read('system/settings/settings.xml'))
s = root.find(".//setting[@id='videoscreen.hadessdrgamut']")
need(s is not None and s.findtext('default') == '0' and s.get('type') == 'integer' and
     [o.text for o in s.findall('.//option')] == ['0', '1'],
     'videoscreen.hadessdrgamut: BT.709 (0, the default) or BT.2020 (1)')
b = root.find(".//setting[@id='videoscreen.hadessdrbt2020']")
need(b is not None and any(d.get('type') == 'enable' and d.get('setting') == 'videoscreen.hadessdrgamut' and
                           d.text == '0' for d in b.findall('.//dependency')),
     '"Keep the wide colours of SDR videos" only while SDR videos go out in BT.709')

# the window system
w = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
at = w.find('int CWinSystemGbmGLESContext::SdrVideoContainer(std::string* why) const')
body = w[at:w.find('\n}\n', at)] if at >= 0 else ''
need('SETTING_VIDEOSCREEN_HADESSDRGAMUT' in body and 'PlainContainerOfSetting(' in body and
     'SDRWIDE::Check(SdrWideFacts(true, static_cast<int>(asked)))' in body,
     'SdrVideoContainer(): the setting, checked with the facts of an SDR output in a wide container')

# the renderer
r = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
need(re.search(r'SDRWIDE::PlainCandidate\(picture\.color_transfer\)\s*\?\s*CServiceBroker::GetWinSystem\(\)->'
               r'SdrVideoContainer\(&sdrPlainWhy\)', r) is not None,
     'Configure() asks for the container of an SDR video only')
need('mappedSdr, sdrMapped, sdrPlain))' in r, 'Configure() gives it to SdrWideConfigure()')
need(re.search(r'else if \(ordinary && plainContainer != 0 && SDRWIDE::PlainCandidate\(picture\.color_transfer\)\)'
               r'[^}]*SetSdrWide\(&picture, plainContainer, true\)', r, re.S) is not None,
     'SdrWideConfigure(): an SDR video of the ordinary output, set up in that container')
need('if (m_sdrWide && (m_sdrWideMapped || m_sdrWidePlain) && !m_passthroughHDR)' in r,
     'DrawnPrimaries(): the shaders draw it into the container')
need(re.search(r'if \(m_sdrWidePlain\s*\?\s*!KODI::UTILS::SDRWIDE::PlainCandidate\(buf\.m_srcColTransfer\)', r)
     is not None, 'CheckVideoParameters(): it ends where the video is no longer SDR')

# the shaders
y = read('xbmc/cores/VideoPlayer/VideoRenderers/VideoShaders/YUV2RGBShaderGLES.cpp')
need(re.search(r'm_conversionAlone = true;\n[^}]*m_dstPrimaries = dstPrimaries;', y) is not None,
     'a conversion alone keeps its destination')
need('KODI::UTILS::SDRWIDE::ConversionAloneGamma(\n        m_dstPrimaries, m_convMatrix.GetGammaSrc())' in y and
     'glUniform1f(m_hGammaSrc, m_conversionAlone ? alone : m_convMatrix.GetGammaSrc());' in y and
     'glUniform1f(m_hGammaDstInv, 1 / (m_conversionAlone ? alone : m_convMatrix.GetGammaDst()));' in y,
     'both exponents of a conversion alone are ConversionAloneGamma(): the same on both sides')

# the player information
v = read('addons/skin.estuary/xml/Variables.xml')
need(re.search(r'<variable name="HadesOutSignalVar">.*?hades\.out\.signal\),sdr\) \+ \[String\.IsEqual\('
               r'Window\(Home\)\.Property\(hades\.out\.colorspace\),BT2020_RGB\).*?">SDR \(BT\.2020\)</value>', v, re.S)
     is not None, 'the Signal row says SDR (BT.2020) where the display is told BT.2020')
print('SDR-GAMUT-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
