# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""HDR10+ over DisplayPort on Intel graphics in the source of Kodi: its setting (expert, off, shown where there is
something to choose, reset with the others, tried when it is turned on), and that nothing sends or tells of HDR10+ by
the property of the connector alone. usage: hdr10plusdp_src.py <kodi tree>"""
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


ID = 'videoscreen.hadeshdr10plusdp'
found = ET.parse(K / 'system/settings/settings.xml').findall(f".//setting[@id='{ID}']")
s = found[0] if len(found) == 1 else None
need(s is not None and s.findtext('default') == 'false' and s.findtext('level') == '3', 'expert, and off')
need(s is not None and [(d.get('type'), d.get('on'), d.get('name')) for d in s.iter('dependency')] ==
     [('visible', 'property', 'supportshdr10plusdp')], 'shown only where the output offers the choice')
need('try_emplace("supportshdr10plusdp", SupportsHdr10PlusDpChoice);' in read('xbmc/settings/SettingConditions.cpp'),
     'the condition that shows it is known to the settings')
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = re.search(r'HADES_RESET\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
need(reset is not None and f'    "{ID}",\n' in reset.group(1), 'reset with the settings of Hades')
need('settingId == CSettings::SETTING_VIDEOSCREEN_HADESHDR10PLUSDP)\n  {\n'
     '    if (CWinSystemBase* winSystem = CServiceBroker::GetWinSystem())\n'
     '      winSystem->TriedSettingChanged(\n' in body(ds, 'void CDisplaySettings::OnSettingChanged('),
     'its change is told to the window system once it is done')
need('CSettings::SETTING_VIDEOSCREEN_HADESHDR10PLUSDP' in body(read('xbmc/settings/Settings.cpp'),
                                                               'void CSettings::InitializeISettingCallbacks()'),
     'registered for that')

ws = read(G + 'WinSystemGbm.cpp')
gc = read(G + 'WinSystemGbmGLESContext.cpp')
need('  m_hdr10PlusDpOn = -1;\n' in body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'read again with each video')
for name in ('int CWinSystemGbm::HDR10PlusOutputVersion() const', 'void CWinSystemGbm::SetHDR10Plus(',
             'CHDRCapabilities CWinSystemGbm::GetDisplayHDRCapabilities() const'):
    need('HDR10PlusSends(*connector)' in body(ws, name), 'asks whether the connector sends it: ' + name.split('::')[1])
# the property by itself: what takes a packet away, what reads back what is sent, the slots of amdgpu, and the reason that
# the player information gives, which asks for both
alone = {name: len(re.findall(r'SupportsProperty\(CHDR10PlusOutput::PROPERTY\)', body(ws, name))) for name in
         ('void CWinSystemGbm::ResetHDR10Plus()', 'std::optional<std::array<uint8_t, 27>> CWinSystemGbm::HDR10PlusSent()',
          'void CWinSystemGbm::HDR10PlusCommitted()', 'bool CWinSystemGbm::HDR10PlusSends(',
          'std::string CWinSystemGbm::HDR10PlusNotSentWhy() const')}
need(all(n == 1 for n in alone.values()) and
     len(re.findall(r'SupportsProperty\(CHDR10PlusOutput::PROPERTY\)', ws)) == 10 and
     'HDR10PlusSends(*connector)' in body(ws, 'std::string CWinSystemGbm::HDR10PlusNotSentWhy() const') and
     'SupportsProperty(CHDR10PlusOutput::PROPERTY)' not in gc, 'nothing else goes by the property alone')
send = body(ws, 'void CWinSystemGbm::SetHDR10Plus(')
need('  output.coloursHad =\n      !HDR10PlusOnRequest(*connector) ||\n'
     '      (!modeset && m_hdr10Plus.ColoursHad(CHDR10PlusOutput::Clock::now()));\n' in send and
     0 < send.find('output.coloursHad =') < send.find('switch (m_hdr10Plus.Next(output, payload))'),
     'over DisplayPort the display is told the colorimetry before HDR10+ takes the place of its packet')
need('  if (mayModeset)\n    m_hdr10Plus.SignalCommitted(CHDR10PlusOutput::Clock::now());\n' in ws and
     ws.count('m_hdr10Plus.SignalCommitted(') == 1, '... since the last commit that could set a mode')
modes = [ws[max(0, m.start() - 90):m.start()] for m in re.finditer(r'CDVPlusModeStart::NeededFor\(', ws)] + \
        [gc[max(0, m.start() - 90):m.start()] for m in re.finditer(r'CDVPlusModeStart::NeededFor\(', gc)]
need(len(modes) == 3 and all('!HDR10PlusOnRequest(' in m for m in modes),
     'over DisplayPort the mode does not carry it: no mode is set again, and none waits, for it')

gb = read('addons/resource.language.en_gb/resources/strings.po')
for n in range(66600, 66608):
    m = re.search(r'msgctxt "#%d"\n(msgid ".+"\n)' % n, gb)
    ok = m is not None
    for l in ('es_es', 'es_ar', 'es_mx'):
        t = read(f'system/language-overlay/resource.language.{l}/strings.po')
        ok = ok and re.search(r'msgctxt "#%d"\n%smsgstr ".+"\n' % (n, re.escape(m.group(1))), t) is not None
    need(ok, f'the text {n} in English and Spanish, of the same English')
print('HDR10PLUSDP-SRC ' + ('FAILED' if failed else 'PASSED'))
sys.exit(failed != 0)
