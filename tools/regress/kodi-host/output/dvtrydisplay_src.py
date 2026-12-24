# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Dolby Vision tried on a display whose Dolby Vision block is of an unknown version, in the source of Kodi: its setting
(off, shown to such a display only, reset with the others, tried when it is turned on), how the kernel is told, that the
display is read as it is everywhere else, and the report. usage: dvtrydisplay_src.py <kodi tree>"""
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


ID = 'videoscreen.hadesdvtrydisplay'
found = ET.parse(K / 'system/settings/settings.xml').findall(f".//setting[@id='{ID}']")
s = found[0] if len(found) == 1 else None
need(s is not None and s.findtext('default') == 'false' and s.findtext('level') == '2', 'advanced, and off')
need(s is not None and [(d.get('type'), d.get('setting') or d.get('name'), d.text) for d in s.iter('dependency')] ==
     [('enable', 'videoscreen.hadesdvnative', 'true'), ('visible', 'supportsdvtrydisplay', None)],
     'shown only to a display of an unknown block, with native Dolby Vision output only')
need('try_emplace("supportsdvtrydisplay", SupportsDVTryDisplayChoice);' in read('xbmc/settings/SettingConditions.cpp'),
     'the condition that shows it is known to the settings')
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = re.search(r'HADES_RESET\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
need(reset is not None and f'    "{ID}",\n' in reset.group(1), 'reset with the settings of Hades')
need(re.search(r'settingId == CSettings::SETTING_VIDEOSCREEN_HADESDVTRYDISPLAY \|\|\n[^{]*\)\n  \{\n'
               r'    if \(CWinSystemBase\* winSystem = CServiceBroker::GetWinSystem\(\)\)\n'
               r'      winSystem->TriedSettingChanged\(\n', body(ds, 'void CDisplaySettings::OnSettingChanged(')) is not None,
     'its change is told to the window system once it is done')
need('CSettings::SETTING_VIDEOSCREEN_HADESDVTRYDISPLAY' in body(read('xbmc/settings/Settings.cpp'),
                                                                'void CSettings::InitializeISettingCallbacks()'),
     'registered for that')

ws = read(G + 'WinSystemGbm.cpp')
gc = read(G + 'WinSystemGbmGLESContext.cpp')
oh = read(G + 'drm/OutputHandover.cpp')
need('  m_dvDisplayOn = -1;\n' in body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'read again with each video')
need('  m_dvTryDisplayChoice = COutputHandover::SupportsUnread(connector);\n' in
     body(ws, 'void CWinSystemGbm::ReadDVConverterOutput(CDRMConnector& connector)'),
     'whether the output can is read when it is taken')
native = body(ws, 'bool CWinSystemGbm::SupportsNativeDVOutput(bool anyMode, bool report) const')
order = [native.find(t) for t in (
    'DV_DISPLAY::Reason(info.get(), signal)', 'COutputHandover::DriverOf(*connector)',
    'info->DolbyVisionTried() && !COutputHandover::SupportsUnread(*connector)',
    'DV_DISPLAY::NeedsRangeSelection(signal) &&', '!DV_DISPLAY::Takes2160p60(*info, signal) && mode &&')]
need(-1 not in order and order == sorted(order), 'an output that cannot send it says so, and the other conditions stand')
begin = body(gc, 'bool CWinSystemGbmGLESContext::BeginDVBridge(')
need(0 < begin.find('m_outputHandover.SetDisplayTried(DVDolbyVideoBlock().tried);') < begin.find('m_outputHandover.TakeOver('),
     'the output is told of it before it is taken')
need('  kind.unread = m_displayTried && standard && driver == Driver::KMS_PROPERTIES;\n' in
     body(oh, 'bool COutputHandover::TakeOver(\n'), 'with the Standard tunnel of the kernel alone')
need(re.search(r'KERNEL_SIGNALS\[\] = \{[^}]*KERNEL_UNREAD\}', oh) is not None,
     'a Kodi that ended with it on finds it and puts it off')
# the display as tried is given by DVDisplayInfo() alone; what it is made of is written where the EDID is read
need(ws.count('TakeDolbyVisionAsTried()') == 1 and
     'TakeDolbyVisionAsTried()' in body(ws, 'CDisplayInfo> CWinSystemGbm::DVDisplayInfo() const') and
     not [p for p in (K / 'xbmc').rglob('*.cpp') if p.name != 'WinSystemGbm.cpp' and
          'TakeDolbyVisionAsTried' in p.read_text(errors='replace')], 'no other display is ever taken so')
need(len(re.findall(r'(?<![\w.])m_dvInfo\b', ws)) == 8, 'and nothing goes round it')
report = body(ws, 'void CWinSystemGbm::OfferDVDisplayReport(')
need('ShowAndGetInput(' in report and report.find('closed)\n    return;') < report.find('SaveReport(') and
     ws.count('OfferDVDisplayReport(') == 2 and
     '  if (kept && way == DV_TRIAL::Way::DISPLAY)\n    OfferDVDisplayReport(heading);' in
     body(ws, 'void CWinSystemGbm::TrySetting('), 'the report is written only once the person asked for it')
need(not re.search(r'http|curl|Upload|GetHostName|GetCurrentProfile|Serial|EdidIdentity', report), 'and goes nowhere')

gb = read('addons/resource.language.en_gb/resources/strings.po')
for n in range(66608, 66617):
    m = re.search(r'msgctxt "#%d"\n(msgid ".+"\n)' % n, gb)
    ok = m is not None
    for l in ('es_es', 'es_ar', 'es_mx'):
        t = read(f'system/language-overlay/resource.language.{l}/strings.po')
        ok = ok and re.search(r'msgctxt "#%d"\n%smsgstr ".+"\n' % (n, re.escape(m.group(1))), t) is not None
    need(ok, f'the text {n} in English and Spanish, of the same English')
print('DVTRYDISPLAY-SRC ' + ('FAILED' if failed else 'PASSED'))
sys.exit(failed != 0)
