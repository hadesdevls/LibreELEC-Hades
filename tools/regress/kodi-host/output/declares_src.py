#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# declares_src.py <Kodi tree>: what the display declares for skins (hades.tv.*) and the test of a display converter
# in the source, what dvconverter_test.cpp cannot run (issue #57). The thirteen keys of the display, its light (3.0.1) and the two of the
# converter are published for every skin from PublishDVInfo() before anything of the player information, each one
# set, empty where it does not apply; again when the count of the window system moved (Kodi's start, each hot-plug
# event, each new output, a test of the converter kept) or the display information is another one; the player
# information neither sets nor clears them. The converter is read again at each hot-plug event and its display is the
# EDID of the output. The test is an action of the settings at the expert level, shown where the connector has
# DVBRIDGE_DV_CONVERTER and enabled with native output, run by the window system; its question goes away by itself
# after 15 seconds, the trial ends before its answer is read, only a Yes with native output counts, and the reset of
# the settings of Hades accounts for it (an action has no value). Its strings: the label and help for the settings
# window in Estuary, and every string of it in English and in Spanish of Spain, Argentina and Mexico.
# Prints FAIL lines and DECLARES-SRC PASSED or FAILED (n) last.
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
    # the body of a function whose definition starts with head, to its first closing brace at the start of a line
    # (the newline of its last statement kept)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b + 1] if b > 0 else ''


G = 'xbmc/windowing/gbm/'
KEYS = ['hades.tv.hdr', 'hades.tv.dv', 'hades.tv.dvversion', 'hades.tv.vrrmin', 'hades.tv.vrrmax', 'hades.tv.frl',
        'hades.tv.frllanes', 'hades.tv.frlgbps', 'hades.tv.tmdsmhz', 'hades.tv.features', 'hades.tv.path',
        'hades.tv.address', 'hades.tv.audio', 'hades.tv.converter', 'hades.tv.converterdv',
        'hades.tv.hdrpeak', 'hades.tv.dvpeak', 'hades.tv.dvblack']

# ---- the publication (WinSystemGbmGLESContext.cpp)
gc = read(G + 'WinSystemGbmGLESContext.cpp')
pv = body(gc, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
home = pv.find('  if (!home)\n  {\n    if (!force)\n      PublishPlayerInfo();\n    return;\n  }\n')
call = pv.find('\n  PublishDisplayDeclares();\n')
first = pv.find('SetProperty(')
need(home >= 0 and call > home and first > call,
     'PublishDVInfo() publishes what the display declares once the Home window is there, before its own keys')
pd = body(gc, 'void CWinSystemGbmGLESContext::PublishDisplayDeclares()')
m = re.search(r'static constexpr const char\* KEYS\[\] = \{(.*?)\};', pd, re.S)
need(m is not None and re.findall(r'"([^"]+)"', m.group(1)) == KEYS,
     'the keys published: the thirteen of the display, the two of the converter and its light, in their order')
need('  if (generation == m_declaresPublishedGen && display == m_declaresPublishedDisplay)\n    return;\n' in pd and
     '  m_declaresPublishedGen = generation;\n  m_declaresPublishedDisplay = std::move(display);\n' in pd,
     'published again when the count moved or the display information is another one, and only then')
need('home->SetProperty(key, it == keys.end() ? std::string() : it->second);' in pd,
     'every key set, empty where it does not apply (nothing stale)')
need('keys["hades.tv.converter"] = converter;' in pd and 'keys["hades.tv.converterdv"] = converterUse;' in pd and
     'DVConverterSeen(display && display->SupportsLowLatencyDolbyVisionOnly())' in re.sub(r'\(\s+', '(', pd),
     'the converter\'s two keys from the window system, of the form that the display would get')
pi = body(gc, 'void CWinSystemGbmGLESContext::PublishPlayerInfo(')
need(pi != '' and '"hades.tv.' not in pi, 'the player information neither sets nor clears hades.tv.*')

# ---- the count of the window system (WinSystemGbm.cpp, WinSystemGbm.h)
wh = read(G + 'WinSystemGbm.h')
need('std::atomic<unsigned int> m_displayDeclaresGen{1};' in wh and
     'unsigned int m_declaresPublishedGen{0};' in read(G + 'WinSystemGbmGLESContext.h'),
     'the count starts above what was published: published once at the start')
ws = read(G + 'WinSystemGbm.cpp')
GEN = 'm_displayDeclaresGen.fetch_add(1, std::memory_order_acq_rel);'
rm = body(ws, 'void CWinSystemGbm::RefreshModes()')
need(GEN in rm, 'each hot-plug event moves the count (RefreshModes())')
need('RefreshDVConverter(*connector, false);' in rm, 'each hot-plug event reads the converter again')
ao = body(ws, 'void CWinSystemGbm::AdoptOutput()')
need(GEN in ao, 'each new output moves the count (AdoptOutput())')
ut = body(ws, 'std::string CWinSystemGbm::UpdateDVConverterTested()')
need(GEN in ut, 'a test kept moves the count (UpdateDVConverterTested())')
need(ws.count('SetDVConverterDisplay(edid);') == 3 and ws.count('m_displayEdid = edid;') == 3,
     'the converter\'s display is the EDID of the output, wherever that is taken')

# ---- the test (settings, DisplaySettings, the window system)
st = read('system/settings/settings.xml')
m = re.search(r'<setting id="videoscreen.hadesdvconvertertest" type="action".*?</setting>', st, re.S)
blk = m.group(0) if m else ''
need('<level>3</level>' in blk and
     '<dependency type="enable" setting="videoscreen.hadesdvnative" operator="is">true</dependency>' in blk and
     '<dependency type="visible" on="property" name="supportsdvconverter"/>' in blk and
     'label="60700" help="60701"' in blk,
     'the test: an action for experts, shown where a converter is behind the output, enabled with native output')
need(st.find('<setting id="videoscreen.hadesdvconvertertest"') > st.find('<setting id="videoscreen.hadesdvconverter"'),
     'the test after the setting of the converter')
ds = read('xbmc/settings/DisplaySettings.cpp')
need(re.search(r'if \(settingId == CSettings::SETTING_VIDEOSCREEN_HADESDVCONVERTERTEST\)\n  \{\n'
               r'    if \(CWinSystemBase\* winSystem = CServiceBroker::GetWinSystem\(\)\)\n'
               r'      winSystem->TestDVConverter\(\);\n', ds) is not None,
     'the action runs the window system\'s test')
kept = re.search(r'^constexpr std::string_view HADES_RESET_KEPT\[\] = \{\n(.*?)^\};', ds, re.M | re.S)
need(kept is not None and '    "videoscreen.hadesdvconvertertest",\n' in kept.group(1),
     'the reset of the settings of Hades accounts for the action, which has no value (HADES_RESET_KEPT)')
# (the list of CDisplaySettings' callbacks, wherever the id is in it: other settings may follow it)
init = body(read('xbmc/settings/Settings.cpp'), 'void CSettings::InitializeISettingCallbacks()')
reg = re.search(r'GetSettingsManager\(\)->RegisterCallback\(\s*&CDisplaySettings::GetInstance\(\),\s*\{([^}]*)\}\);',
                init)
need(reg is not None and re.search(r'\bCSettings::SETTING_VIDEOSCREEN_HADESDVCONVERTERTEST\b', reg.group(1)) is not None,
     'the action is registered with the settings')
# (3.0: the test of a converter is one of the trials of RunDVTrial())
rt = body(ws, 'DV_TRIAL::End CWinSystemGbm::RunDVTrial(')
q = rt.find('dismissed, CVariant{106}, CVariant{107}, 15000);')
off = rt.find('COutputHandover::SetConverterTrial(false);\n  m_dvTrial = DV_TRIAL::Way::NONE;')
yes = rt.find('const bool works = DV_CONVERTER::TestConfirmed(native, yes, dismissed);')
need(q > 0, 'the question goes away by itself after 15 seconds (No and Yes)')
need(0 < q < off < yes, 'the trial ends before the answer is read')
tb = body(ws, 'void CWinSystemGbm::TestDVConverter()')
q = tb.find('RunDVTrial(')
yes = tb.find('const bool works = end == DV_TRIAL::End::YES;')
need(0 < q < yes and tb.find('WriteDVConverterTests(') > yes and
     re.search(r'DV_CONVERTER::Remember\(std::move\(m_dvConverterKept\),\s*\{id\.key, display, works,', tb[yes:]),
     'only what TestConfirmed() says is kept (a Yes with native output, not dismissed)')
m = re.search(r'  const std::string refused =\s*DV_CONVERTER::TestRefused\(.*?\);\n  if \(!refused\.empty\(\)\)\n  \{\n'
              r'.*?\n    return;\n  \}\n', tb, re.S)
need(m is not None and 0 < m.end() < q, 'the test refuses before anything plays where it cannot be made (TestRefused())')

# ---- the strings
gb = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
need('  if (labelId >= 60700 && labelId <= 60701)\n    return CGUIUtils::GetHadesString(labelId, 57700 + (labelId - 60700));\n'
     in gb, 'the label and help in the language of the interface (Estuary 57700, 57701)')


def po(rel):
    d = {}
    for mm in re.finditer(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"', read(rel)):
        d[int(mm.group(1))] = (mm.group(2), mm.group(3))
    return d


core = po('addons/resource.language.en_gb/resources/strings.po')
E = 'addons/skin.estuary/language/resource.language.%s/strings.po'
en = po(E % 'en_gb')
need(all(core.get(i, ('', ''))[0] for i in range(60700, 60713)), 'the thirteen strings of the test in English (60700-60712)')
need(all(en.get(i - 3000, ('x', ''))[0] == core.get(i, ('', ''))[0] for i in range(60700, 60713)),
     'Estuary in English: the same thirteen (57700-57712)')
for lang in ('es_es', 'es_ar', 'es_mx'):
    es = po(E % lang)
    need(all(es.get(i - 3000, ('', ''))[0] == core.get(i, ('x', ''))[0] and es.get(i - 3000, ('', ''))[1]
             for i in range(60700, 60713)), 'Estuary in Spanish (%s): the thirteen, translated' % lang)

# ---- the HDMI 1.4b signalling and HDR over the tunnel through a converter (issue #57): never asked for where the
# kernel refuses them (DV_CONVERTER::Behind(), HdrTunnelThrough()), and the player information says why. Low-Latency
# (3.1): by its own offer, where the driver has it, and in the form that a converter takes, checked again as the output
# is taken and while it is held
oh = read(G + 'drm/OutputHandover.cpp')
BEHIND = ('  const auto converter = ReadConverter(connector);\n'
          '  if (converter.unreadable || DV_CONVERTER::Behind(converter.value))\n'
          '    return false;\n  switch (DriverFor(connector, &converter))\n')
need(BEHIND in body(oh, 'bool COutputHandover::SupportsHdmi14b(CDRMConnector& connector)'),
     'SupportsHdmi14b(): reject a converter or an unread status before asking the driver with the same reading')
need('  const auto converter = ReadConverter(connector);\n  if (converter.unreadable)\n    return false;\n'
     '  switch (DriverFor(connector, &converter, true))\n'
     in body(oh, 'bool COutputHandover::SupportsLowLatency(CDRMConnector& connector)'),
     'SupportsLowLatency(): an unread status is refused, and a converter by its offer of that form, one reading for both')
to = oh[oh.find('bool COutputHandover::TakeOver('):]
to = to[:to.find('\n}\n')]
drv = to.find('  const Driver driver = DriverOf(*connector, lowLatency);\n')
frm = to.find('  if (lowLatency && LowLatencyAsRgb(*connector) != lowLatencyRgb)\n    return fail(')
need(0 < drv < frm < to.find('m_snapshot.Capture('),
     'TakeOver(): the driver for the form that goes out, and refused where the frames were made in the other form, '
     'before anything of the output is captured')
hdr = body(oh, 'bool COutputHandover::SupportsHdr10Tunnel(CDRMConnector& connector)')
need('  const auto converter = ReadConverter(connector);\n'
     '  return !converter.unreadable && DriverFor(connector, &converter) == Driver::KMS_PROPERTIES &&\n' in hdr and
     'DV_CONVERTER::HdrTunnelThrough(converter.value,' in hdr,
     'SupportsHdr10Tunnel(): through a display converter only where it is the LSPCON of the board')
ws = read(G + 'WinSystemGbm.cpp')
sn = body(ws, 'bool CWinSystemGbm::SupportsNativeDVOutput(bool anyMode, bool report) const')
sc = sn.find('  else if (hdmi14b && DV_CONVERTER::Behind(COutputHandover::ConverterVerdict(*connector)))\n')
need(sc >= 0 and sn.find('code = "signalconverter";', sc) > sc and
     sn.find('code = "lldriver";') > sc and sn.find('code = "hdmi14bdriver";') > sc,
     'SupportsNativeDVOutput(): the HDMI 1.4b signalling through a converter: "signalconverter", before the driver is '
     'asked')
sl = sn.find('  else if (lowLatency && !COutputHandover::HasLowLatency(*connector) &&\n'
             '           DV_CONVERTER::Behind(COutputHandover::ConverterVerdict(*connector)))\n')
of = sn.find('  else if ((backend = COutputHandover::DriverOf(*connector, lowLatency)) ==\n')
need(0 < sl < sn.find('code = "signalconverter";', sl) < of < sc and
     of < sn.find('COutputHandover::ConverterOffer(*connector, lowLatency)') < sc and
     'COutputHandover::ConverterWay(*connector, lowLatency)' in sn,
     'SupportsNativeDVOutput(): Low-Latency through a converter: "signalconverter" where the driver has none there, and '
     'then what the offer of that form says')
ll = body(ws, 'bool CWinSystemGbm::NativeDVLowLatencyOverStandard() const')
lw = ll.find('  if (way == DV_DISPLAY::LowLatencyWay::LOW_LATENCY && connector &&\n'
             '      !COutputHandover::SupportsLowLatency(*connector))\n')
need(lw >= 0 and ll.find('    return false;\n', lw) > lw and
     ll.find('  if (way != DV_DISPLAY::LowLatencyWay::STANDARD)\n') > lw,
     'Low-Latency over Standard: Standard where the output cannot send Low-Latency')
MAP = ('<value condition="String.IsEqual(Window(Home).Property(hades.dv.reason),signalconverter)">'
       '$LOCALIZE[66291]</value>')
for rel in ('addons/skin.estuary/xml/Variables.xml', 'system/hades/HadesIncludes.xml'):
    text = read(rel)
    need(MAP in text, '%s: the reason "signalconverter" says 66291' % rel)
    # Low-Latency through a converter goes out as RGB of 8 bits: wherever the form of the signal is said
    ll = [i for i, line in enumerate(text.split('\n')) if 'hades.dv.transport),lowlatency)">YCbCr 4:2:2, 12 bits<' in line]
    lines = text.split('\n')
    need(len(ll) == 4 and all(lines[i - 1] == lines[i].replace(
        ',lowlatency)">YCbCr 4:2:2, 12 bits<', ',lowlatency) + String.IsEqual(Window(Home).Property(hades.dv.signal),rgb)">'
                                               'RGB, 8 bits<') for i in ll),
         '%s: ... and Low-Latency through a converter as RGB, 8 bits, before each of its four YCbCr 4:2:2' % rel)
need('{"signalconverter", 66291}' in read('xbmc/utils/EngineNowText.cpp'), 'the panel says 66291 as well')
es = po('system/language-overlay/resource.language.es_es/strings.po')
need(all(core.get(i, ('', ''))[0] != '' and es.get(i, ('', ''))[0] == core[i][0] and es[i][1] != '' for i in (66290, 66291)),
     'the two texts of a form that does not go through, or is off, in English and in Spanish')
need('CVariant{refused == "lloff" ? CGUIUtils::GetHadesString(66290, 66290)' in tb,
     'the test on a display of Low-Latency only, with it off: 66290')

# ---- the form of Low-Latency (3.1), from the connector to the frames and to what is told
bb = body(gc, 'bool CWinSystemGbmGLESContext::BeginDVBridge(')
rgb = bb.find('COutputHandover::LowLatencyAsRgb(*connector)')
bad = bb.find('    if (!rgb)\n      return DVBridgeBeginRejected("low-latency-form");\n')
st1 = bb.find('m_dvBridge->SetLowLatency(lowLatency ? &m_dvLowLatencyMapping : nullptr, lowLatencyRgb)')
tk = bb.find('m_outputHandover.TakeOver(')
need(0 < rgb < bad < st1 < tk and re.search(r'TakeOver\([^;]*?lowLatencyRgb\)', bb[tk:]) is not None,
     'BeginDVBridge(): the form that the connector takes, no native output where it cannot be read, and the same for the '
     'renderer and for the output')
need(len(re.findall(r'SetLowLatency\(&\w+, m_outputHandover\.HeldLowLatencyRgb\(\)\)', gc)) == 2 and
     len(re.findall(r'm_dvBridge->SetLowLatency\(', gc)) == 3, 'a mapping set again while it plays keeps the form')
hs = body(gc, 'bool CWinSystemGbmGLESContext::HeldSignalIsNow() const')
need('COutputHandover::LowLatencyAsRgb(*connector)' in hs and '.value_or(m_outputHandover.HeldLowLatencyRgb())' in hs,
     'HeldSignalIsNow(): another signal where the output takes the other form now')
need('    if (d.transport == 3 && m_outputHandover.HeldLowLatencyRgb())\n      info["hades.dv.signal"] = "rgb";\n' in pv,
     'the player information says that it goes out as RGB')
need('NoteDVTrial(true, {}, m_outputHandover.HeldLowLatency());' in gc, 'the test is told the form that went out')

print('DECLARES-SRC PASSED' if not fails else 'DECLARES-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
