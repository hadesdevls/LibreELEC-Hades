# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Native Dolby Vision at 1920x1080 in the source of Kodi: its setting (expert, off, reset with the others), the trial
that turning it on runs, and where the size of native output is used. usage: dv1080_src.py <kodi tree>"""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

K = Path(sys.argv[1])
G = 'xbmc/windowing/gbm/'
failed = 0


def need(ok, what):
    global failed
    print(('ok: ' if ok else 'FAIL: ') + what)
    failed += not ok


def read(path):
    return (K / path).read_text()


def body(source, head):
    start = source.find(head)
    end = source.find('\n}\n', start)
    return source[start:end] if start >= 0 and end > start else ''


ID = 'videoscreen.hadesdv1080'
found = ET.parse(K / 'system/settings/settings.xml').findall(f".//setting[@id='{ID}']")
s = found[0] if len(found) == 1 else None
need(s is not None and s.findtext('default') == 'false' and s.findtext('level') == '3', 'expert, and off')
need(s is not None and [(d.get('type'), d.get('setting'), d.text) for d in s.iter('dependency')] ==
     [('enable', 'videoscreen.hadesdvnative', 'true')], 'with native Dolby Vision output only')
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = re.search(r'HADES_RESET\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
need(reset is not None and f'    "{ID}",\n' in reset.group(1), 'reset with the settings of Hades')
need(re.search(r'if \(settingId == CSettings::SETTING_VIDEOSCREEN_HADESDV1080\)\n  \{\n'
               r'    if \(CWinSystemBase\* winSystem = CServiceBroker::GetWinSystem\(\)\)\n'
               r'      winSystem->DVRaster1080Changed\(\n', body(ds, 'void CDisplaySettings::OnSettingChanged(')) is not None,
     'its change is told to the window system once it is done')
need('CSettings::SETTING_VIDEOSCREEN_HADESDV1080' in body(read('xbmc/settings/Settings.cpp'),
                                                          'void CSettings::InitializeISettingCallbacks()'),
     'registered for that')

ws = read(G + 'WinSystemGbm.cpp')
changed = body(ws, 'void CWinSystemGbm::DVRaster1080Changed(bool on)')
need('messenger->PostMsg(TMSG_CALLBACK' in changed and 'gbm->TryDVRaster1080();' in changed and
     changed.count('TryDVRaster1080') == 1, 'its trial runs from the thread of the GUI, not within the change')
need('  m_dvRaster1080On = -1;\n' in body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'read again with each video')
native = body(ws, 'bool CWinSystemGbm::SupportsNativeDVOutput(bool anyMode, bool report) const')
need(native.count('DVRasters()') == 1 and 'IsDVTransportMode(*mode, rasters)' in native and
     'ModeRate(*mode) : 0.0, rasters);' in native, 'asked once for each verdict on native output')
need(not re.search(r'IsDVTransportMode\([^(),]*\)', ws), 'no mode is asked without the sizes that count')
flip = body(ws, 'bool CWinSystemGbm::FlipDVBridgePage(')
need('== m_dvRaster.width &&' in flip and '== m_dvRaster.height &&' in flip,
     'a frame of another size than native output was taken in never goes out')

gc = read(G + 'WinSystemGbmGLESContext.cpp')
begin = body(gc, 'bool CWinSystemGbmGLESContext::BeginDVBridge(')
order = [begin.find(t) for t in (
    'hdr10Tunnel ? DVBRIDGE::RasterSize()\n', 'if (m_nWidth != raster.width || m_nHeight != raster.height ||',
    'if (raster.width != m_dvRaster.width)', '!m_dvBridge->SetRaster(raster.width, raster.height)',
    'm_dvRaster = raster;', 'm_dvBridge->UpdateScanout();', 'm_outputHandover.TakeOver(')]
need(-1 not in order and order == sorted(order),
     'native output is taken in the size of the window, never HDR over the tunnel nor another size while it is held')
need('res.iScreenWidth == m_dvRaster.width &&' in body(gc, 'bool CWinSystemGbmGLESContext::DVModeMoves('),
     'a change of mode moves it only to a mode of its size')
for name in ('GetCaptureFramebuffer(', 'BeginDVBridgeHDROverlays(', 'EndDVBridgeHDROverlays(', 'SetDVBridgeSubtitles(',
             'DVCoverBox('):
    b = body(gc, [l for l in gc.splitlines() if 'CWinSystemGbmGLESContext::' + name in l and l[0] not in ' /'][0])
    need('m_dvRaster.width' in b and 'TRANSPORT_WIDTH' not in b, 'drawn over in the size that goes out: ' + name[:-1])
for name in ('CDVMenus::State CWinSystemGbmGLESContext::DVMenusState(', 'bool CWinSystemGbmGLESContext::DVMenusAfterVideo('):
    b = body(gc, name)
    need('m_nWidth == DVBRIDGE::TRANSPORT_WIDTH && m_nHeight == DVBRIDGE::TRANSPORT_HEIGHT' in b,
         'the menus in Dolby Vision stay at 3840x2160: ' + name.split('::')[-1][:-1])

gb = read('addons/resource.language.en_gb/resources/strings.po')
for n in range(66590, 66600):
    m = re.search(r'msgctxt "#%d"\n(msgid ".+"\n)' % n, gb)
    ok = m is not None
    for l in ('es_es', 'es_ar', 'es_mx'):
        t = read(f'system/language-overlay/resource.language.{l}/strings.po')
        ok = ok and re.search(r'msgctxt "#%d"\n%smsgstr ".+"\n' % (n, re.escape(m.group(1))), t) is not None
    need(ok, f'the text {n} in English and Spanish, of the same English')
print('DV1080-SRC ' + ('FAILED' if failed else 'PASSED'))
sys.exit(failed != 0)
