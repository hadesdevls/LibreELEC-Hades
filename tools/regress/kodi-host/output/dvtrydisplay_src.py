# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 Hades
"""Dolby Vision tried on a display whose Dolby Vision block is of an unknown version, in the source of Kodi: its setting
(off, shown to such a display only, reset with the others, tried when it is turned on), how the kernel is told, that the
display is read as it is everywhere else, and the report. And (3.1) standard Dolby Vision tried on one that says
Low-Latency only: the same, and what tells it of the rate of a video and of the menus, and the notices that offer it.
usage: dvtrydisplay_src.py <kodi tree>"""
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


settings = ET.parse(K / 'system/settings/settings.xml')
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = re.search(r'HADES_RESET\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
at_the_tv = re.search(r'TRIED_AT_THE_TV\{\n(.*?)^\};', read('xbmc/network/hadesweb/SettingsList.h'), re.M | re.S)
for name, what in (('display', 'a display of an unknown block'), ('standard', 'one that says Low-Latency only')):
    ID = 'videoscreen.hadesdvtry' + name
    found = settings.findall(f".//setting[@id='{ID}']")
    s = found[0] if len(found) == 1 else None
    need(s is not None and s.findtext('default') == 'false' and s.findtext('level') == '2', f'{name}: advanced, and off')
    need(s is not None and [(d.get('type'), d.get('setting') or d.get('name'), d.text) for d in s.iter('dependency')] ==
         [('enable', 'videoscreen.hadesdvnative', 'true'), ('visible', 'supportsdvtry' + name, None)],
         f'{name}: shown only to {what}, with native Dolby Vision output only')
    need(f'try_emplace("supportsdvtry{name}", SupportsDVTry{name.capitalize()}Choice);' in
         read('xbmc/settings/SettingConditions.cpp'), f'{name}: the condition that shows it is known to the settings')
    need(reset is not None and f'    "{ID}",\n' in reset.group(1), f'{name}: reset with the settings of Hades')
    need(at_the_tv is not None and f'"{ID}"' in at_the_tv.group(1), f'{name}: only somebody in front of the TV turns it on')
    need(re.search(r'settingId == CSettings::SETTING_VIDEOSCREEN_HADESDVTRY' + name.upper() + r' \|\|\n[^{]*\)\n  \{\n'
                   r'    if \(CWinSystemBase\* winSystem = CServiceBroker::GetWinSystem\(\)\)\n'
                   r'      winSystem->TriedSettingChanged\(\n', body(ds, 'void CDisplaySettings::OnSettingChanged(')) is not None,
         f'{name}: its change is told to the window system once it is done')
    need('CSettings::SETTING_VIDEOSCREEN_HADESDVTRY' + name.upper() + ',\n' in
         body(read('xbmc/settings/Settings.cpp'), 'void CSettings::InitializeISettingCallbacks()'), f'{name}: registered for that')

ws = read(G + 'WinSystemGbm.cpp')
gc = read(G + 'WinSystemGbmGLESContext.cpp')
oh = read(G + 'drm/OutputHandover.cpp')
need('  m_dvDisplayOn = -1;\n' in body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'read again with each video')
need('  m_dvStandardOn = -1;\n  m_dvStandardAside = false;\n  m_dvVideoRateTold = false;\n' in
     body(ws, 'bool CWinSystemGbm::DVNewVideo()'), 'standard: so is it, and the video says its rate again')
need('  m_dvTryDisplayChoice = COutputHandover::SupportsUnread(connector);\n'
     '  m_dvTryDisplayLl = COutputHandover::SupportsLowLatency(connector);\n' in
     body(ws, 'void CWinSystemGbm::ReadDVConverterOutput(CDRMConnector& connector)'),
     'whether the output can is read when it is taken')
native = body(ws, 'bool CWinSystemGbm::SupportsNativeDVOutput(bool anyMode, bool report) const')
order = [native.find(t) for t in (
    'DV_DISPLAY::Reason(info.get(), signal)', 'COutputHandover::DriverOf(*connector, lowLatency)',
    'info->DolbyVisionTried() && !COutputHandover::SupportsUnread(*connector)',
    'info->StandardDolbyVisionTried() && !lowLatency &&\n           !COutputHandover::SupportsUnread(*connector)',
    'DV_DISPLAY::NeedsRangeSelection(signal) &&', '!DV_DISPLAY::Takes2160p60(*info, signal) && mode &&')]
need(-1 not in order and order == sorted(order), 'an output that cannot send it says so, and the other conditions stand')
begin = body(gc, 'bool CWinSystemGbmGLESContext::BeginDVBridge(')
need(0 < begin.find('m_outputHandover.SetDisplayTried(dv.tried || (dv.standardTried && !lowLatency));') <
     begin.find('m_outputHandover.TakeOver('),
     'the output is told of it before it is taken: of an unknown block, or of the Standard mode of one of Low-Latency only')
need('  kind.unread = m_displayTried && (standard || (lowLatency && !hdmi14b && !hdr10Tunnel)) &&\n'
     '                driver == Driver::KMS_PROPERTIES;\n' in
     body(oh, 'bool COutputHandover::TakeOver('), 'with the tunnel of the kernel alone, Standard or Low-Latency')
need(re.search(r'KERNEL_SIGNALS\[\] = \{[^}]*KERNEL_UNREAD\}', oh) is not None,
     'a Kodi that ended with it on finds it and puts it off')
# the display as tried is given by DVDisplayInfo() alone; what it is made of is written where the EDID is read
need(ws.count('TakeDolbyVisionAsTried(') == 1 and
     'TakeDolbyVisionAsTried(way == DV_TRIAL::Way::DISPLAY_LL)' in body(ws, 'CDisplayInfo> CWinSystemGbm::DVDisplayInfo() const') and
     not [p for p in (K / 'xbmc').rglob('*.cpp') if p.name != 'WinSystemGbm.cpp' and
          'TakeDolbyVisionAsTried' in p.read_text(errors='replace')], 'no other display is ever taken so')
need(ws.count('TakeStandardDolbyVisionAsTried(') == 1 and
     'TakeStandardDolbyVisionAsTried(way == DV_TRIAL::Way::STANDARD_60)' in body(ws, 'CDisplayInfo> CWinSystemGbm::DVDisplayInfo() const') and
     not [p for p in (K / 'xbmc').rglob('*.cpp') if p.name != 'WinSystemGbm.cpp' and
          'TakeStandardDolbyVisionAsTried' in p.read_text(errors='replace')], 'standard: nor is any other one')
need(len(re.findall(r'(?<![\w.])m_dvInfo\b', ws)) == 10, 'and nothing goes round it')
report = body(ws, 'void CWinSystemGbm::OfferDVDisplayReport(')
need('ShowAndGetInput(' in report and report.find('closed)\n    return;') < report.find('SaveReport(') and
     ws.count('OfferDVDisplayReport(') == 2 and
     '  if (kept && DV_TRIAL::IsDisplay(way))\n    OfferDVDisplayReport(heading);' in
     body(ws, 'void CWinSystemGbm::TrySetting('), 'the report is written only once the person asked for it')
need(not re.search(r'http|curl|Upload|GetHostName|GetCurrentProfile|Serial|EdidIdentity', report), 'and goes nowhere')

# (3.1) its Low-Latency: what the person sets by hand of that form is there without its other setting, and the log says
# where the target comes from
both = '<or>\n                <condition setting="videoscreen.hadesdvlowlatency" operator="is">true</condition>\n' \
       '                <condition setting="videoscreen.hadesdvtrydisplay" operator="is">true</condition>\n              </or>'
xml = read('system/settings/settings.xml')
for name in ('hadesdvllcurve', 'hadesdvllmanual', 'hadesdvllpeak', 'hadesdvllgamut', 'hadesdvllblack'):
    at = xml.find(f'<setting id="videoscreen.{name}"')
    need(at > 0 and both in xml[at:xml.find('</setting>', at)], f'{name} can be set where a display is tried in Low-Latency')
need(': dv.tried ? TriedTargetFrom(DeclaredDisplay().get())' in gc, 'the log says where its target comes from')

# (3.1) standard Dolby Vision on a display that says Low-Latency only, up to the rate that was seen: who tells it the rate of
# a video, before anything asks for its signal, and that of the menus; and where the trial is offered
res = body(read('xbmc/windowing/Resolution.cpp'), 'RESOLUTION CResolutionUtils::ChooseBestResolution(')
told = res.find('fps = CServiceBroker::GetWinSystem()->VideoModeRate(videoFps);')
need(0 < told < res.find('GetVideoResolution()') and res.count('videoFps') == 2,
     'standard: a mode is chosen for the rate that the window system gives back')
r = body(read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp'), 'bool CLinuxRendererGLES::Configure(')
need(0 < r.find('dvWindow->DVVideoRate(fps);') < r.find('const bool native = WantsDVBridge(picture);'),
     'standard: the rate is known before the renderer asks whether it draws natively')
menus = body(gc, 'CDVMenus::State CWinSystemGbmGLESContext::DVMenusState(')
need(0 < menus.find('  if (!s.video && !forSdr)\n    DVMenusRate();\n') < menus.find('signal = NativeDVSignal();'),
     'standard: and that of the menus before their signal, while nothing plays')
need(re.search(r'if \(DV_TRIAL::IsStandard\(m_dvTrial\)\)\n    return false;\n',
               body(ws, 'bool CWinSystemGbm::NativeDVLowLatencyOverStandard() const')) is not None,
     'standard: its trial shows that mode whatever is asked of Low-Latency')
for f, old in (('DVStreamWithoutNativeOutput', 'lowLatency ? CGUIUtils::GetHadesString(59872, 51922)'),
               ('DVLowLatencyOnlyUsed', 'CGUIUtils::GetHadesString(63401, 55401)')):
    n = body(ws, f'void CWinSystemGbm::{f}()')
    need(0 < n.find('->SupportsLowLatencyDolbyVisionOnly())\n    return;') < n.find('tryStandard = DVStandardOffered();') and
         re.search(r'tryStandard +\? TryStandardText\(\)\s+: ' + re.escape(old), n) is not None and
         n.count('tryStandard ? TRY_STANDARD_TIME : TOAST_DISPLAY_TIME);') == 1,
         f'standard: {f}() offers it, for long enough to be read, and says what it said before where it cannot')

gb = read('addons/resource.language.en_gb/resources/strings.po')
for n in (*range(66608, 66617), 67767, 67768, 67769, *range(67792, 67797)):
    m = re.search(r'msgctxt "#%d"\n(msgid ".+"\n)' % n, gb)
    ok = m is not None
    for l in ('es_es', 'es_ar', 'es_mx') if n < 67790 else ('es_es',):
        t = read(f'system/language-overlay/resource.language.{l}/strings.po')
        ok = ok and re.search(r'msgctxt "#%d"\n%smsgstr ".+"\n' % (n, re.escape(m.group(1))), t) is not None
    need(ok, f'the text {n} in English and Spanish, of the same English')
print('DVTRYDISPLAY-SRC ' + ('FAILED' if failed else 'PASSED'))
sys.exit(failed != 0)
