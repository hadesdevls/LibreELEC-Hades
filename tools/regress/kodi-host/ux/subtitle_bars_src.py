# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# subtitle_bars_src.py <Kodi tree>: in the source (the settings and the renderers need Kodi running), "Subtitles in
# films with black bars" (subtitles.hadesbars; issue #40, wright96d: the two settings of 1.3.2 folded into one beside
# Position on screen, and a margin of its own for films with bars): the setting next to Position on screen, with the
# three values and the default that moves nothing; its margin, only for inside the picture; the two booleans of
# 1.3.2 kept, hidden, and taken over when the settings are loaded; the margin given the vertical margin by a file of
# an earlier build; the renderers reading the setting and the margin, and nothing else reading the booleans; the reset
# of the settings of Hades; and the strings, in English and Spanish, with the old ones gone.
# Prints FAIL lines and SUBTITLE-BARS-SRC PASSED or FAILED (n) last.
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


# the settings
root = ET.fromstring(read('system/settings/settings.xml'))
group = None
for g in root.iter('group'):
    ids = [s.get('id') for s in g.findall('setting')]
    if 'subtitles.align' in ids:
        group = g
ids = [s.get('id') for s in group.findall('setting')] if group is not None else []
need(ids[:3] == ['subtitles.align', 'subtitles.hadesbars', 'subtitles.hadesbarsmargin'],
     'the setting and its margin right under Position on screen (found %s)' % ids[:3])
s = root.find(".//setting[@id='subtitles.hadesbars']")
need(s is not None and s.get('type') == 'integer' and s.findtext('default') == '0' and s.findtext('level') == '1' and
     [(o.get('label'), o.text) for o in s.findall('.//option')] == [('64558', '0'), ('64559', '1'), ('64560', '2')] and
     (s.get('label'), s.get('help')) == ('64556', '64557'),
     'subtitles.hadesbars: where Position on screen puts them (0, the default), in the bar (1), inside the picture (2)')
mv = root.find(".//setting[@id='subtitles.marginvertical']")
mg = root.find(".//setting[@id='subtitles.hadesbarsmargin']")
same = mv is not None and mg is not None and all(
    mv.findtext('constraints/' + c) == mg.findtext('constraints/' + c) for c in ('minimum', 'step', 'maximum'))
need(mg is not None and mg.get('type') == 'number' and mg.findtext('default') == mv.findtext('default') and same and
     mg.findtext('control/format') == mv.findtext('control/format'),
     'subtitles.hadesbarsmargin: the default, the range and the format of the vertical margin')
need(mg is not None and [(d.get('type'), d.get('setting'), d.get('operator'), d.text)
                         for d in mg.findall('.//dependency')] == [('enable', 'subtitles.hadesbars', 'is', '2')],
     'the margin is greyed out unless subtitles go inside the picture')
for old in ('subtitles.hadesinbars', 'subtitles.hadesinpicture'):
    o = root.find(".//setting[@id='%s']" % old)
    need(o is not None and o.get('type') == 'boolean' and o.findtext('visible') == 'false' and
         o.findtext('default') == 'false' and o.get('label') is None,
         '%s kept for earlier builds, hidden, off by default' % old)

# the take-overs when the settings are loaded
c = read('xbmc/settings/Settings.cpp')
need(re.search(r'takeOvers\.push_back\(\{CSettings::SETTING_SUBTITLES_HADESBARS,\s*'
               r'CSettings::SETTING_SUBTITLES_HADESINBARS,\s*KODI::SUBTITLES::BARS::InBarFromOld, '
               r'KODI::SUBTITLES::BARS::InBarToOld\}\);', c) is not None and
     re.search(r'takeOvers\.push_back\(\{CSettings::SETTING_SUBTITLES_HADESBARS,\s*'
               r'CSettings::SETTING_SUBTITLES_HADESINPICTURE,\s*KODI::SUBTITLES::BARS::InPictureFromOld,\s*'
               r'KODI::SUBTITLES::BARS::InPictureToOld\}\);', c) is not None,
     'HadesTakeOvers(): the setting takes over both booleans')
at = c.find('bool TakeOverBarsMargin(const TiXmlElement* root, CSettingsManager& manager)')
body = c[at:c.find('\n}\n', at)] if at >= 0 else ''
need('std::string_view(id) == CSettings::SETTING_SUBTITLES_HADESBARSMARGIN' in body and
     'return false;' in body and 'SETTING_SUBTITLES_MARGINVERTICAL' in body and
     'margin->SetValue(vertical->GetValue())' in body,
     'TakeOverBarsMargin(): a file without the margin gives it the vertical margin saved there')
at = c.find('bool CSettings::Load(const TiXmlElement* root, bool& updated)')
load = c[at:c.find('\n}\n', at)] if at >= 0 else ''
need(re.search(r'if \(MigrateHadesSettings\(\*GetSettingsManager\(\)\)\)\s*updated = true;\s*'
               r'if \(TakeOverBarsMargin\(root, \*GetSettingsManager\(\)\)\)\s*updated = true;', load) is not None,
     'CSettings::Load(): the margin taken over after the values are read, and the file saved then')

# who reads what
for f in ('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp',
          'xbmc/cores/VideoPlayer/VideoRenderers/RenderManager.cpp'):
    t = read(f)
    need('GetInt(CSettings::SETTING_SUBTITLES_HADESBARS)' in t and 'SETTING_SUBTITLES_HADESIN' not in t,
         '%s reads the setting, not the booleans' % os.path.basename(f))
readers = []
for d, _, files in os.walk(os.path.join(K, 'xbmc')):
    for n in files:
        if n.endswith(('.cpp', '.h')):
            p = os.path.join(d, n)
            if re.search(r'SETTING_SUBTITLES_HADESIN(BARS|PICTURE)\b', open(p, encoding='utf-8', errors='replace').read()):
                readers.append(os.path.relpath(p, K))
need(sorted(readers) == ['xbmc/settings/Settings.cpp', 'xbmc/settings/Settings.h'],
     'only the take-over uses the booleans (found %s)' % sorted(readers))
o = read('xbmc/cores/VideoPlayer/VideoRenderers/OverlayRenderer.cpp')
need('BarsPlace(g.rect.Height(), "picture", BarsPictureMargin())' in o and
     'BarsPlaceTop(g.rect.Height(), BarsPictureMargin())' in o and
     'm_subtitleVerticalMargin))' not in o,
     'picture subtitles inside the picture: by the margin from the bars, at the bottom and at the top')
need(re.search(r'const float margin = BARS::TextMarginOf\(SUBTITLES::STYLE::VIEWPORT_HEIGHT,\s*'
               r'static_cast<double>\(m_barsMarginPerc\), frame\);', o) is not None,
     'text inside the picture: by the margin from the bars')
need('m_barsMarginPerc = settings->GetBarsMarginPerc();' in o, 'LoadSettings() takes the margin')
ss = read('xbmc/settings/SubtitlesSettings.cpp')
need(re.search(r'RegisterCallback\([^;]*CSettings::SETTING_SUBTITLES_HADESBARSMARGIN', ss, re.S) is not None and
     'GetNumber(CSettings::SETTING_SUBTITLES_HADESBARSMARGIN)' in ss,
     'a change of the margin reaches the renderer of the subtitles')

# the reset of the settings of Hades
ds = read('xbmc/settings/DisplaySettings.cpp')
reset = ds[ds.find('HADES_RESET[] = {'):ds.find('};', ds.find('HADES_RESET[] = {'))]
kept = ds[ds.find('HADES_RESET_KEPT[] = {'):ds.find('};', ds.find('HADES_RESET_KEPT[] = {'))]
need('"subtitles.hadesbars"' in reset and '"subtitles.hadesbarsmargin"' in reset and
     '"subtitles.hadesinbars"' in kept and '"subtitles.hadesinpicture"' in kept and
     'hadesin' not in reset,
     'the reset: the setting and its margin go back to their defaults, the booleans are kept states')

# the strings
core = read('addons/resource.language.en_gb/resources/strings.po')
for i in range(64556, 64563):
    need(re.search(r'msgctxt "#%d"\nmsgid "[^"]' % i, core) is not None, 'core en_gb #%d' % i)
for gone in (62450, 62451, 63830, 63831):
    need('msgctxt "#%d"' % gone not in core, 'core en_gb: #%d of 1.3.2 gone' % gone)
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    est = read('addons/skin.estuary/language/resource.language.%s/strings.po' % lang)
    for i in range(64556, 64563):
        m = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"' % i, est)
        cm = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"' % i, core)
        need(m is not None and cm is not None and m.group(1) == cm.group(1) and
             (m.group(2) == '' if lang == 'en_gb' else m.group(2) != ''),
             'Estuary %s #%d: the English of the core%s' % (lang, i, '' if lang == 'en_gb' else ', translated'))
    for gone in (54450, 54451, 55830, 55831):
        need('msgctxt "#%d"' % gone not in est, 'Estuary %s: #%d of 1.3.2 gone' % (lang, gone))
gd = read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp')
# (a range of the same numbers in Estuary that holds them, whatever else of Hades it holds and whatever other ranges
# of the same numbers come before it)
same = [r for r in re.finditer(r'if \(labelId >= (\d+) && labelId <= (\d+)\)\s+return CGUIUtils::GetHadesString\(labelId, labelId\);', gd)
        if int(r.group(1)) <= 64556 and int(r.group(2)) >= 64562]
need(len(same) > 0 and 'labelId == 62450' not in gd,
     'the settings dialog takes 64556 to 64562 from Estuary')

print('SUBTITLE-BARS-SRC PASSED' if not fails else 'SUBTITLE-BARS-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
