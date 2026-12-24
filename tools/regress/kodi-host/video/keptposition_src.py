# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# keptposition_src.py <Kodi tree> (2.0): in the source, "Keep subtitles where you move them" (subtitles.hadeskeepposition)
# as keptposition_test.cpp models it: the setting, off by default, under the settings of Position on screen and only
# for Manual and Bottom of screen, and the offset kept, hidden; the renderer of subtitles using SubtitleKeptPosition.h
# where its position is the player's, with Kodi's own position worked out as before, the position given back by the
# player not kept, the offset written outside its lock and saved when the playback stops, and forgotten at a flush;
# the offset forgotten when the setting is turned on or off; both in the reset of the settings of Hades; the strings,
# in English and Spanish, mapped to Estuary by the settings dialog.
# Prints FAIL lines and KEPTPOSITION-SRC PASSED or FAILED (n) last.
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
    try:
        return open(os.path.join(K, p), encoding='utf-8').read()
    except OSError:
        need(False, 'cannot read ' + p)
        return ''


def body(src, signature):
    at = src.find(signature)
    return src[at:src.find('\n}\n', at) + 3] if at >= 0 else ''


# the settings
root = ET.fromstring(read('system/settings/settings.xml') or '<x/>')
group = None
for g in root.iter('group'):
    if 'subtitles.align' in [s.get('id') for s in g.findall('setting')]:
        group = g
ids = [s.get('id') for s in group.findall('setting')] if group is not None else []
need('subtitles.hadeskeepposition' in ids and 'subtitles.hadesbarsmargin' in ids and
     ids.index('subtitles.hadeskeepposition') > ids.index('subtitles.hadesbarsmargin') and
     'subtitles.fontname' in ids and ids.index('subtitles.hadeskeepposition') < ids.index('subtitles.fontname'),
     'the setting in the group of Position on screen, after the black bars and before the font')
s = root.find(".//setting[@id='subtitles.hadeskeepposition']")
need(s is not None and s.get('type') == 'boolean' and s.findtext('default') == 'false' and
     s.findtext('level') == '2' and (s.get('label'), s.get('help')) == ('64000', '64001') and
     s.findtext('visible') is None,
     'subtitles.hadeskeepposition: shown, off by default (Kodi), advanced, #64000 and #64001')
deps = s.findall('.//dependency') if s is not None else []
need(len(deps) == 1 and deps[0].get('type') == 'enable' and
     sorted((c.get('setting'), c.text) for c in deps[0].iter('condition')) ==
     [('subtitles.align', '0'), ('subtitles.align', '2')] and deps[0].find('or') is not None,
     'subtitles.hadeskeepposition: only for Manual (0) and Bottom of screen (2), where the actions move subtitles')
k = root.find(".//setting[@id='subtitles.hadeskeptposition']")
need(k is not None and k.get('type') == 'integer' and k.findtext('visible') == 'false' and
     k.findtext('default') == '0' and k.findtext('constraints/minimum') == '-10000' and
     k.findtext('constraints/maximum') == '10000' and k.get('label') is None,
     'subtitles.hadeskeptposition: hidden, nothing kept by default, at most the whole height either way')
# Kodi rejects a setting with no control unless it is internal (CSetting::Deserialize).
need(k is not None and k.findtext('level') == '4' and k.find('control') is None,
     'the hidden subtitle offset must load as an internal setting')
st = read('xbmc/settings/Settings.h')
need('SETTING_SUBTITLES_HADESKEEPPOSITION = "subtitles.hadeskeepposition";' in st and
     'SETTING_SUBTITLES_HADESKEPTPOSITION = "subtitles.hadeskeptposition";' in st, 'Settings.h names both')

# the settings of subtitles
ss = read('xbmc/settings/SubtitlesSettings.cpp')
reg = ss[ss.find('m_settings->RegisterCallback('):ss.find('});', ss.find('m_settings->RegisterCallback('))]
need('CSettings::SETTING_SUBTITLES_HADESKEEPPOSITION' in reg and 'HADESKEPTPOSITION' not in reg,
     'a change of the setting reaches CSubtitlesSettings; one of the offset kept does not (nothing to do then)')
oc = body(ss, 'void CSubtitlesSettings::OnSettingChanged(')
need(re.search(r'if \(setting->GetId\(\) == CSettings::SETTING_SUBTITLES_HADESKEEPPOSITION\)\n'
               r'    m_settings->SetInt\(CSettings::SETTING_SUBTITLES_HADESKEPTPOSITION, 0\);', oc) is not None,
     'turning the setting on or off forgets the offset kept')
need('return m_settings->GetBool(CSettings::SETTING_SUBTITLES_HADESKEEPPOSITION);' in
     body(ss, 'bool CSubtitlesSettings::IsKeepPositionEnabled() const') and
     'return m_settings->GetInt(CSettings::SETTING_SUBTITLES_HADESKEPTPOSITION);' in
     body(ss, 'int CSubtitlesSettings::GetKeptPosition() const') and
     'm_settings->SetInt(CSettings::SETTING_SUBTITLES_HADESKEPTPOSITION, parts);' in
     body(ss, 'void CSubtitlesSettings::SetKeptPosition(int parts) const'),
     'CSubtitlesSettings reads the setting and reads and writes the offset kept')

# the renderer
R = 'xbmc/cores/VideoPlayer/VideoRenderers/'
o = read(R + 'OverlayRenderer.cpp')
reset = body(o, 'void CRenderer::ResetSubtitlePosition()')
kodi = ['    pos = resInfo.iSubtitles - m_subtitleVerticalMargin;',
        '    pos = static_cast<int>(m_rv.Height()) - m_subtitleVerticalMargin + resInfo.Overscan.top;']
need(all(l in reset for l in kodi), 'ResetSubtitlePosition(): Kodi\'s position worked out as before')
ret = reset.find('  if (!m_positionIsPlayers)\n    return;')
use = reset.find('  pos = m_keptPosition.Reset(\n      pos, height, KeepsPosition(),\n'
                 '      CServiceBroker::GetSettingsComponent()->GetSubtitlesSettings()->GetKeptPosition(),\n'
                 '      resInfo.Overscan.top, KeptPositionBottom(resInfo.Overscan.bottom, resInfo.iHeight));')
need(0 <= ret < use, 'ResetSubtitlePosition(): the offset kept, after Kodi\'s position, only where the position is the '
                     'player\'s')
need(re.search(r'const int height\{m_subtitleAlign == SUBTITLES::Align::MANUAL \? resInfo\.iHeight\s*'
               r': static_cast<int>\(m_rv\.Height\(\)\)\};', reset) is not None,
     'ResetSubtitlePosition(): the height that Kodi measures its position on: of the mode in Manual, of the view '
     'otherwise')
need(re.search(r'\n  m_keptPosition\.SetResetting\(true\);\n  appPlayer->SetSubtitleVerticalPosition\(pos, false\);\n'
               r'  m_keptPosition\.SetResetting\(false\);\n\}', reset) is not None,
     'ResetSubtitlePosition(): what the player gives back is not taken as a move')
sv = body(o, 'void CRenderer::SetSubtitleVerticalPosition(const int value, bool save)')
need(re.search(r'\n    if \(m_positionIsPlayers\)\n      kept = m_keptPosition\.Moved\(value, save && m_subtitleAlign == '
               r'SUBTITLES::Align::MANUAL,\s*KeepsPosition\(\)\);\n  \}\n', sv) is not None,
     'SetSubtitleVerticalPosition(): a move given to the keeper, under the lock, where the position is the player\'s, '
     'with "save" in Manual')
need(re.search(r'\n  \}\n  // \(outside the lock[^\n]*\n  if \(kept\)\n    CServiceBroker::GetSettingsComponent\(\)->'
               r'GetSubtitlesSettings\(\)->SetKeptPosition\(\*kept\);\n\}', sv) is not None,
     'SetSubtitleVerticalPosition(): the offset written to the settings outside the lock of the renderer')
need('m_subtitlePosResInfo = POSRESINFO_SAVE_CHANGES;' in sv and 'm_saveSubtitlePosition = true;' in sv,
     'SetSubtitleVerticalPosition(): Manual with "save" as before')
kp = body(o, 'bool CRenderer::KeepsPosition() const')
need(re.search(r'return \(m_subtitleAlign == SUBTITLES::Align::MANUAL \|\|\s*m_subtitleAlign == '
               r'SUBTITLES::Align::BOTTOM_OUTSIDE\) &&\s*CServiceBroker::GetSettingsComponent\(\)->'
               r'GetSubtitlesSettings\(\)->IsKeepPositionEnabled\(\);', kp) is not None,
     'KeepsPosition(): the setting, in Manual and Bottom of screen only')
kb = body(o, 'int CRenderer::KeptPositionBottom(int overscanBottom, int guiHeight) const')
pc = read('xbmc/video/PlayerController.cpp')
need('if (m_subtitleAlign != SUBTITLES::Align::BOTTOM_OUTSIDE)\n    return overscanBottom;' in kb and
     re.search(r'return overscanBottom \+\s*static_cast<int>\(\s*static_cast<float>\(guiHeight\) / 100 \*\s*'
               r'CServiceBroker::GetSettingsComponent\(\)->GetSubtitlesSettings\(\)->GetVerticalMarginPerc\(\)\);',
               kb) is not None and
     pc.count('resInfo.Overscan.bottom + static_cast<int>(static_cast<float>(resInfo.iHeight) / 100 *') == 2,
     'KeptPositionBottom(): the lowest position of the actions of CPlayerController')
un = body(o, 'void CRenderer::UnInit()')
need(re.search(r'std::unique_lock lock\(m_section\);\n    saveKept = m_keptPosition\.TakeSave\(\);', un) is not None and
     re.search(r'  if \(m_saveSubtitlePosition\)\n  \{\n    m_saveSubtitlePosition = false;\n    CDisplaySettings::'
               r'GetInstance\(\)\.UpdateCalibrations\(\);\n    CServiceBroker::GetSettingsComponent\(\)->GetSettings\(\)->'
               r'Save\(\);\n  \}\n  else if \(saveKept\)\n    CServiceBroker::GetSettingsComponent\(\)->GetSettings\(\)->'
               r'Save\(\);\n\n  Flush\(\);', un) is not None,
     'UnInit(): the calibration as before, and the settings saved once for an offset kept')
need('  m_keptPosition.Clear(); // (Hades)\n}' in body(o, 'void CRenderer::Reset()'),
     'Reset(): a flush forgets Kodi\'s position until it is worked out again')
h = read(R + 'OverlayRenderer.h')
need('#include "SubtitleKeptPosition.h"' in h and 'KODI::SUBTITLES::KEPT_POSITION::CKeeper m_keptPosition;' in h,
     'OverlayRenderer.h: the keeper')
need(re.search(r'\n\s+SubtitleKeptPosition\.h\n', read(R + 'CMakeLists.txt')) is not None, 'CMakeLists.txt: the header')
need('HADESKEPT' not in pc and 'HADESKEEP' not in pc and 'KeptPosition' not in pc,
     'CPlayerController moves subtitles as before: the renderer keeps the move')

# the reset of the settings of Hades
ds = read('xbmc/settings/DisplaySettings.cpp')
at = ds.find('HADES_RESET[] = {')
reset_list = re.sub(r'//[^\n]*', '', ds[at:ds.find('};', at)]) if at >= 0 else ''
at = ds.find('HADES_RESET_KEPT[] = {')
kept_list = re.sub(r'//[^\n]*', '', ds[at:ds.find('};', at)]) if at >= 0 else ''
need('"subtitles.hadeskeepposition"' in reset_list and '"subtitles.hadeskeptposition"' in reset_list and
     'hadeskeep' not in kept_list and 'hadeskept' not in kept_list,
     'the reset of Hades: the setting off and the offset kept forgotten')

# the strings
core = read('addons/resource.language.en_gb/resources/strings.po')
gd = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
need(re.search(r'if \(labelId == 64000 \|\| labelId == 64001\)\n    return CGUIUtils::GetHadesString\(labelId, 57900 \+ '
               r'\(labelId - 64000\)\);', gd) is not None, 'the settings dialog takes #64000 and #64001 from Estuary')
for i in (0, 1):
    cm = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)+)"\nmsgstr ""' % (64000 + i), core)
    need(cm is not None, 'core en_gb #%d' % (64000 + i))
    for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
        est = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
        m = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"' % (57900 + i), est)
        need(m is not None and cm is not None and m.group(1) == cm.group(1) and
             (m.group(2) == '' if lang == 'en_gb' else m.group(2) != ''),
             'Estuary %s #%d: the English of the core%s' % (lang, 57900 + i, '' if lang == 'en_gb' else ', translated'))
        if m and lang != 'en_gb':
            words = {'es_es': ('mueves', 'vídeo'), 'es_ar': ('movés', 'video'), 'es_mx': ('mueves', 'video')}[lang]
            need(words[0] in m.group(2) and (i == 0 or words[1] in m.group(2)),
                 'Estuary %s #%d: in its Spanish (%s)' % (lang, 57900 + i, ', '.join(words)))

print('KEPTPOSITION-SRC PASSED' if not fails else 'KEPTPOSITION-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
