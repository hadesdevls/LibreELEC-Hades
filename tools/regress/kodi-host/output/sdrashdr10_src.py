#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# sdrashdr10_src.py <Kodi tree>: an SDR video sent in HDR10 (videoscreen.hadessdrashdr10, SdrAsHdr10.h) in the source,
# what sdrashdr10_test.cpp and sdrashdr10_gl.py cannot run: a setting off by default, Expert, under "Use HDR display
# capabilities", shown where the display takes HDR (or in expert mode), greyed out while Kodi's HDR output is off and
# reset with the settings of Hades; where brighter than mastered starts and how much of it is given shown while it is
# on; the renderer that asks for it after Dolby Vision, the conversions and the menus in Dolby Vision that carry SDR,
# sets the output up for the picture made for it, goes back to SDR whole where any of its steps is refused, draws it in
# full range under the composite and passes no HDR of its own through; every pass of it into the framebuffer of its
# own, and nothing drawn where there is none; configured again when the answer changes; no capture of the renderer's
# own, no 3D LUT and no limited range for it; what it was left with a video's output or with its renderer; the player
# information in Estuary, in the other skins and its strings in English and in every language of the overlay.
# Prints FAIL lines and SDRASHDR10-SRC PASSED or FAILED (n) last.
import os
import re
import sys

K = sys.argv[1]
fails = []
G = 'xbmc/windowing/gbm/'
V = 'xbmc/cores/VideoPlayer/VideoRenderers/'
ID = 'videoscreen.hadessdrashdr10'


def need(cond, text):
    print(('ok   ' if cond else 'FAIL: ') + text)
    if not cond:
        fails.append(text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head, to its first closing brace at the start of a line
    a = text.find(head)
    b = text.find('\n}\n', a)
    return text[a:b + 1] if a >= 0 and b > 0 else ''


def order(text, *parts):
    at = [text.find(p) for p in parts]
    return min(at) >= 0 and at == sorted(at)


def entry(xml, name):
    m = re.search(r'\n( *)<setting id="%s"(.*?)\n\1</setting>' % re.escape(name), xml, re.S)
    return m.group(0) if m else ''


# ---- the setting
xml = read('system/settings/settings.xml')
own = entry(xml, ID)
need('parent="winsystem.ishdrdisplay" type="integer" label="66230" help="66231"' in own and
     re.search(r'<level>3</level>\s*<default>0</default>', own) is not None, 'the setting: Expert, off by default')
need(re.findall(r'<option label="(\d+)">(\d)</option>', own) == [('351', '0'), ('66232', '1'), ('64109', '2'),
                                                                 ('64110', '3')], '... its four values')
need('<dependency type="enable" setting="winsystem.ishdrdisplay">true</dependency>' in own and
     '<condition on="property" name="ishdrdisplay" />' in own and
     '<condition on="property" name="hadesexpertlevel" />' in own and 'HAVE_GBM' in own and 'HAS_GLES' in own,
     '... with the HDR output of Kodi, for a display with HDR')
for other in ('start', 'amount'):
    need('<condition setting="%s" operator="!is">0</condition>' % ID in entry(xml, 'videoscreen.hadesdvbrighter' + other),
         'brighter than mastered, its %s: shown while it is on' % other)
need('    "%s",\n' % ID in read('xbmc/settings/DisplaySettings.cpp'), 'reset with the settings of Hades')

# ---- the renderer
r = read(V + 'LinuxRendererGLES.cpp')
conf = body(r, 'bool CLinuxRendererGLES::Configure(')
need('  bool sdrAsHdr10 = !convert && !plain && dvWindow && !m_sdrInMenus && !WantsDVBridge(picture) &&\n'
     '                    dvWindow->SdrAsHdr10Wanted(picture, fps);\n' in conf,
     'asked after Dolby Vision, what the bridge maps and the menus in Dolby Vision that carry SDR')
need('  if (sdrAsHdr10)\n    dvWindow->SdrAsHdr10Picture(picture, hdr10);\n' in conf and
     'const VideoPicture& output = convert || plain || sdrAsHdr10 ? hdr10 : picture;' in conf,
     'the output is set up for the picture made for it')
back = conf[conf.find('  if (sdrAsHdr10 && !('):]
back = back[:back.find('\n  }\n')]
need(order(back, 'm_passthroughHDR &&', 'SetGuiCompositing(AVCOL_TRC_SMPTE2084) &&',
           'dvWindow->SdrAsHdr10Begin(picture, fps)', 'dvWindow->SdrAsHdr10Failed(', 'sdrAsHdr10 = false;',
           'SetGuiCompositing(0)', 'SetVideoOutput(&picture)', 'SetColorimetry(&picture)', 'SetHDR(&picture)'),
     'any step refused: the whole output of SDR again')
need('  m_sdrAsHdr10 = sdrAsHdr10;\n  if (sdrAsHdr10)\n  {\n    m_passthroughHDR = false;\n    m_fullRange = true;\n'
     '  }\n' in conf, 'drawn as SDR, in full range')
need('m_hdrFboActive = m_hdrFboActive || sdrAsHdr10;' in conf, 'the GUI is composited over it')
need('if (!m_passthroughHDR && !sdrAsHdr10 &&' in conf and 'if (convert || plain || sdrAsHdr10)\n    '
     'dvWindow->NoteSourceColour(&picture);' in conf, 'its colorimetry is not told again, and the source stays the video')
video = body(r, 'void CLinuxRendererGLES::RenderUpdateVideo(')
need(order(video, '  const CSdrAsHdr10Target sdrTarget(m_sdrAsHdr10);\n  if (m_sdrAsHdr10 && !sdrTarget.Bound())\n'
           '    return;\n', '  if (clear)\n', '  DrawFrame(flags, index, clear);\n'),
     'every pass goes into its framebuffer, and none is drawn without it')
target = r[r.find('class CSdrAsHdr10Target'):r.find('} // namespace')]
need('m_bound = m_window && m_window->BeginSdrAsHdr10Video();' in target and
     re.search(r'~CSdrAsHdr10Target\(\)\s*\{\s*if \(m_bound\)\s*m_window->EndSdrAsHdr10Video\(\);', target) is not None,
     '... and is converted as it ends')
need(re.search(r'\(window && !m_sdrInMenus &&\s*window->SdrAsHdr10Wanted\(picture, m_upscaleConfigFps\.load\('
               r'std::memory_order_relaxed\)\)\) != m_sdrAsHdr10 \|\|', body(r, 'bool CLinuxRendererGLES::DVBridgeConfigChanged('))
     is not None, 'configured again when the answer changes')
need('m_renderOrientation != 0 || m_sdrAsHdr10)' in r, 'no capture of the renderer\'s own')
take = body(r, 'void CLinuxRendererGLES::Lut3dTake()')
need('  const bool inHdr = m_sdrAsHdr10 || m_sdrInMenus;\n' in take and
     re.search(r'window->LutFor\(inHdr\s*\? LUT::Output::SDR_IN_HDR\n', take) is not None,
     'no 3D LUT of the SDR of the display (only the colour that the user gives the film)')
need('    m_hdrFboActive = false;\n    m_sdrAsHdr10 = false;\n' in body(r, 'void CLinuxRendererGLES::UnInit('),
     'it ends with its renderer')

# ---- the window system
c = read(G + 'WinSystemGbmGLESContext.cpp')
need('  m_sdrAsHdr10 = false;\n  m_sdrAsHdr10Shown = "";\n' in body(c, 'bool CWinSystemGbmGLESContext::SetVideoOutput('),
     'any output of a video sets it up again')
need(order(c, '  Hdr10MenusUpdate();\n  // Hades: ... and an SDR video sent in HDR10',
           '  if (m_sdrAsHdr10)\n    SdrAsHdr10Update();\n'), 'looked at with each frame while it goes out')
need('  if (!m_dvMenusSdr && !m_sdrAsHdr10 && m_dvMenusSdrFbo.IsValid())\n    DVMenusReleaseSdrFbo();\n' in c,
     'its framebuffer is kept while it goes out, and let go after')
now = body(c, 'CWinSystemGbmGLESContext::SdrAsHdr10Choice CWinSystemGbmGLESContext::SdrAsHdr10Now(')
need(order(now, 'if (now.mode != CSdrAsHdr10::OFF)\n  {\n', 'IsHDRDisplaySettingEnabled()'),
     'nothing is asked of the display while the setting is off')
up = body(c, 'int CWinSystemGbmGLESContext::RenderUpscaled(')
need('const bool sdrAsHdr10 = m_sdrAsHdr10 && m_dvMenusSdrBound;' in up and
     'SetConversionTarget(into, limited, sdrAsHdr10 ? 10 : GetOutputCodeBits());' in up and
     'const bool limited = !sdrAsHdr10 && UseLimitedColor();' in up and
     re.search(r'LutFor\(sdrAsHdr10\s*\? DISPLAY_LUT::Output::SDR_IN_HDR\n', up) is not None and
     'CopyConversion(into, m_nWidth, m_nHeight, limited, &area, shiftX, shiftY)' in up,
     'an upscaler draws into its framebuffer, in full range, without the 3D LUT')
need('{"hades.out.sdrashdr10", m_sdrAsHdr10Shown.load()},' in c, 'the player information is told')

# ---- the player information, and the strings
for f in ('addons/skin.estuary/xml/Variables.xml', 'system/hades/HadesIncludes.xml'):
    skin = read(f)
    pairs = re.findall(r'hades\.out\.signal\),pq\) \+ String\.IsEqual\(Window\(Home\)\.Property\(hades\.out\.sdrashdr10\)'
                       r',exact\)">\$LOCALIZE\[66233\]</value>\n[^\n]*!String\.IsEmpty\(Window\(Home\)\.Property\('
                       r'hades\.out\.sdrashdr10\)\)">\$LOCALIZE\[66234\]</value>\n[^\n]*hades\.out\.signal\),pq\)">', skin)
    need(len(pairs) == skin.count('Property(hades.out.signal),pq)">') > 0, '%s: the row Signal says it' % os.path.basename(f))


def strings(path):
    return {int(i): (en, tr) for i, en, tr in
            re.findall(r'msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"', read(path))}


en = strings('addons/resource.language.en_gb/resources/strings.po')
IDS = range(66230, 66235)
need(all(en.get(i, ('',))[0] for i in IDS), 'its strings in English')
text = en.get(66231, ('',))[0]
need('matter of taste' in text and 'not the most faithful' in text and 'Off by default' in text and
     en.get(66230, ('',))[0].endswith('(not the most faithful)'), 'they say that it is a matter of taste')
need(all("'%s'" % 'SDR videos in HDR10' in en.get(i, ('',))[0] for i in (63961, 63963)),
     'the start and the amount of brighter than mastered name it')
over = os.path.join(K, 'system/language-overlay')
# (a folder with its langinfo.xml alone is of a language that has no texts here)
langs = sorted(d for d in os.listdir(over) if os.path.isfile(os.path.join(over, d, 'strings.po'))) if os.path.isdir(over) else []
bad = []
for d in langs:
    s = strings('system/language-overlay/%s/strings.po' % d)
    if d == 'resource.language.en_us':  # (what is not written otherwise there is read from en_gb)
        s = {**{i: (en[i][0], en[i][0]) for i in IDS if i in en}, **s}
    if not all(s.get(i, ('', ''))[0] == en.get(i, ('-',))[0] and s[i][1] for i in IDS):
        bad.append(d + ' lacks one')
        continue
    keep = {66230: ('SDR', 'HDR10'), 66231: ('SDR', 'HDR10', 'Dolby Vision', 'cd/m2'), 66233: ('HDR10 (PQ)', 'SDR'),
            66234: ('SDR > HDR10',)}
    bad += ['%s #%d without %s' % (d, i, w) for i, words in keep.items() for w in words
            if w not in s[i][1].replace('cd/m²', 'cd/m2')]
need(len(langs) == 72 and not bad, 'and in the 72 languages of the overlay' + (': ' + '; '.join(bad[:6]) if bad else ''))

print('SDRASHDR10-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
