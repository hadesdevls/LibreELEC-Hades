# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# by_hand_src.py <Kodi tree>: in the source, what the tests of PictureByHand.h and DisplayValues.h cannot run (3.0):
#  - every setting of the film by hand is an integer whose default and centre is 0, within limits that the engine takes,
#    with a name and a help in English and in the Spanish of Spain, Argentina and Mexico; it is in the profiles, in the
#    window of the player and among what the player information says that was changed;
#  - the window of the display has a slider, with its words, for every value of the fine adjustment, in their order;
#  - a change of any of them reaches the picture of now, a text that cannot be read whole is not kept, and what is of the
#    display is noted for the display in use and shown again with it;
#  - what is of a display (DisplayValues.h) is a setting that there is;
#  - every word that the code asks for (66730 to 66899) is in the strings.
# Prints FAIL lines and BY-HAND-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.etree.ElementTree as ET

K, THEME = sys.argv[1:3]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def body(text, signature):
    at = text.find(signature)
    if at < 0:
        return ''
    start = text.index('{', at)
    depth = 0
    for i in range(start, len(text)):
        depth += (text[i] == '{') - (text[i] == '}')
        if depth == 0:
            return text[start:i + 1]
    return ''


root = ET.fromstring(read('system/settings/settings.xml'))
xml = {s.get('id'): s for s in root.iter('setting')}
strings = {}
for lang, path in (('en_gb', 'addons/resource.language.en_gb/resources/strings.po'),
                   ('es_es', 'system/language-overlay/resource.language.es_es/strings.po'),
                   ('es_ar', 'system/language-overlay/resource.language.es_ar/strings.po'),
                   ('es_mx', 'system/language-overlay/resource.language.es_mx/strings.po')):
    strings[lang] = {int(n): (i, s) for n, i, s in
                     re.findall(r'msgctxt "#(\d+)"\nmsgid "(.*)"\nmsgstr "(.*)"', read(path))}
en = strings['en_gb']


def worded(n, what):
    need(n in en and en[n][0], f'{what}: no string #{n}')
    for lang in ('es_es', 'es_ar', 'es_mx'):
        need(n in strings[lang] and strings[lang][n][1] and strings[lang][n][0] == en.get(n, ('',))[0],
             f'{what}: #{n} is not in {lang}, or its English is another')


# the film's
profiles = read('xbmc/settings/HadesProfiles.h')
lst = body(profiles, 'inline const std::vector<std::string>& Settings()')
FILM = re.findall(r'"(videoscreen\.hades(?:map|scene|filmpeak|curve|sat|hue|raisedblack)[a-z]*)"', lst)
need(len(FILM) == 24, f'a profile holds {len(FILM)} settings of the film by hand, 24 expected')
dialog = read('xbmc/dialogs/GUIDialogHadesPicture.cpp')
ids = dict(re.findall(r'SETTING_(VIDEOSCREEN_HADES[A-Z]+) =\s*"([^"]+)"', read('xbmc/settings/Settings.h')))
shown = [ids.get(n) for n in re.findall(r'CSettings::SETTING_(VIDEOSCREEN_HADES[A-Z]+)', body(dialog, 'std::array<const char*, 24> FILM'))]
need(sorted(filter(None, shown)) == sorted(FILM), f'the window of the film has other settings: {sorted(set(FILM) ^ set(filter(None, shown)))}')
changed = read('xbmc/settings/PictureDefaults.h')
LIMITS = {'map': (-100, 100), 'sat': (-100, 100), 'hue': (-30, 30)}
for sid in FILM:
    s = xml.get(sid)
    need(s is not None, f'{sid} is not in settings.xml')
    if s is None:
        continue
    need(s.get('type') == 'integer' and s.findtext('default') == '0', f'{sid} is no integer that starts at 0')
    for n in ('label', 'help'):
        worded(int(s.get(n)), sid)
    for key, (low, high) in LIMITS.items():
        if sid.startswith('videoscreen.hades' + key):
            c = s.find('constraints')
            at = [int(c.findtext(x)) for x in ('minimum', 'step', 'maximum')]
            need(at[0] == low and at[2] == high and (0 - low) % at[1] == 0, f'{sid} goes from {at[0]} to {at[2]} by {at[1]}')
    need(f'{{"{sid}", ' in changed, f'the player information does not say that {sid} was changed')
manager = read('xbmc/guilib/GUIWindowManager.cpp')
for draws, times in (('void CGUIWindowManager::RenderPassSingle() const', 2), ('void CGUIWindowManager::RenderPassDual() const', 4)):
    b = body(manager, draws)
    need(b.count('DrawWindow(') == times and 'DoRender(' not in b, f'{draws}: a window that is not cut to the shape of the screen')
cut = body(manager, 'explicit CCutToScreenShape(int window)')
need('CCutToScreenShape cut(window->GetID());' in body(manager, 'void DrawWindow(') and 'if (window == WINDOW_FULLSCREEN_VIDEO ||' in cut,
     'the shape of the screen cuts the picture of the video, or not the menus')
need('picture = window == WINDOW_SLIDESHOW || window == WINDOW_VISUALISATION || window == WINDOW_FULLSCREEN_GAME;' in cut and
     'beside = picture ? EdgeInsets{} : info.guiInsets;' in cut and all(f'beside.{edge}' in cut for edge in ('left', 'top', 'right', 'bottom')),
     'what a skin draws beside the menus is seen, or a photograph is cut')
fillers = read('xbmc/settings/Settings.cpp')
for sid in FILM:
    name = (xml[sid].findtext('constraints/options') or '').strip() if xml.get(sid) is not None else None
    if name: # (or a list of its own, of texts)
        need(f'"{name}", CGUIDialogHadesPicture::' in fillers, f'nobody fills the values of {sid} ({name})')

# the display's
hand = read('xbmc/windowing/gbm/PictureByHand.h')
values = re.findall(r'^      \{"([a-z]+)", -?[\d.]+f', body(hand, 'inline const std::array<FineValue, 11>& FineValues()'), re.M)
words = re.findall(r'\{(\d+), (\d+), "[^"]*"\}', body(read('xbmc/windowing/gbm/PictureByHandKodi.h'), 'constexpr std::array<FineWord, 11> FINE_WORDS'))
need(len(values) == 11 and [int(w[0]) for w in words] == list(range(66785, 66796)), 'the fine adjustment has other sliders than values')
EXPECT = {'black': 'Black', 'white': 'White', 'gamma': 'Gamma', 'red': 'Red, bright tones', 'green': 'Green, bright tones',
          'blue': 'Blue, bright tones', 'redlow': 'Red, dark tones', 'greenlow': 'Green, dark tones', 'bluelow': 'Blue, dark tones',
          'temperature': 'White temperature', 'tint': 'White tint'}
for value, (label, _) in zip(values, words):
    need(en.get(int(label), ('',))[0] == EXPECT.get(value), f'the slider of {value} says "{en.get(int(label), ("",))[0]}"')
for entry in re.findall(r'\{"(videoscreen\.[a-z0-9]+)", (?:true|false)\}', read('xbmc/windowing/gbm/DisplayValues.h')):
    need(entry in xml, f'{entry}, kept for each display, is no setting')

# the window says whether a value acts, while it is moved
told = body(dialog, 'std::string CGUIDialogHadesPicture::StateText(')
need('Strings().Get(BY_HAND::StateWord(state))' in told and 'window->HandNow()' in told, 'the window does not say what became of a value')
need(re.search(r'OutputTakesSdrAdjustment\(\) != \(m_what == What::DISPLAY_SDR\)\)\s+return \{\};', told) is not None,
     'the window says of an adjustment what became of the other one')
need('m_stateTold = StateText(*setting);' in body(dialog, 'CVariant CGUIDialogHadesPicture::HadesHelp(') and
     re.search(r'StateText\(\*setting\) != m_stateTold\)\s+SetDescription\(HadesHelp\(setting\)\);',
               body(dialog, 'void CGUIDialogHadesPicture::FrameMove(')) is not None, 'the window says what was true before')
state = re.search(r'enum class State\n\{(.*?)\n\};', hand, re.S)
listed = re.search(r'constexpr int words\[\] = \{([^}]*)\};', body(hand, 'inline int StateWord('))
need(state is not None and listed is not None and
     len(re.findall(r'^  [A-Z_]+,', state.group(1), re.M)) == len(set(re.split(r',\s+', listed.group(1).strip()))), 'a state without words of its own')

# ... its rows show what it sets itself, and it makes way for the comparison
moved = body(dialog, 'void CGUIDialogHadesPicture::OnSettingChanged(')
need('  CGUIDialogSettingsManualBase::OnSettingChanged(setting);\n  if (m_putting)\n    return;' in moved,
     'back to normal leaves the values of before in the rows')
need('ShowLutHalf(15s);\n      Aside(true);' in body(dialog, 'void CGUIDialogHadesPicture::OnSettingAction(') and
     'if (!m_aside)\n    CGUIDialogSettingsManualBase::Render();' in body(dialog, 'void CGUIDialogHadesPicture::Render('),
     'the window covers the half of the film that it compares')
need('!window->LutHalf()' in body(dialog, 'void CGUIDialogHadesPicture::FrameMove(') and
     'Aside(false);\n        return true;' in body(dialog, 'bool CGUIDialogHadesPicture::OnAction('),
     'the window does not come back after the comparison')

# it is at the side, in both skins, with a film playing and without one (the window that a viewer knows, whichever way
# it was opened), and the player controls make way for it
need('{"hadespicture", WINDOW_DIALOG_HADES_PICTURE}' in read('xbmc/input/WindowTranslator.cpp'), 'the window has no name for the skins')
for name, place, layout in (('Estuary', os.path.join(K, 'addons/skin.estuary/xml'), 'DialogSettingsAside'), ('Hades', THEME, 'HadesSettingsAside')):
    pages = {f: open(os.path.join(place, f), encoding='utf-8').read() for f in ('DialogSettings.xml', 'Includes_SettingsDialog.xml', 'VideoOSD.xml')}
    named = dict(re.findall(r'<expression name="(\w+)">([^<]*)</expression>', pages['Includes_SettingsDialog.xml']))
    aside = re.findall(r'<include condition="\$EXP\[(\w+)\]">%s</include>' % layout, pages['DialogSettings.xml'])
    need(len(aside) == 1 and 'Window.IsActive(hadespicture)' in named.get(aside[0], '').split(' | '), f'{name}: the window is not always at the side')
    need('| Window.IsVisible(hadespicture) |' in pages['VideoOSD.xml'], f'{name}: the player controls stay over the window')
# (they only count the time while nothing else over them takes the keys, and this window is one that does)
for name, place in (('Estuary', os.path.join(K, 'addons/skin.estuary/xml')), ('Hades', THEME)):
    timer = open(os.path.join(place, 'Timers.xml'), encoding='utf-8').read().split('<name>autoclosevideoosd</name>')[1].split('</timer>')[0]
    start, reset = (re.search(f'<{part}[^>]*>(.*?)</{part}>', timer).group(1) for part in ('start', 'reset'))
    need(' + Window.IsModalDialogTopmost(videoosd)' in start and '|' not in start and
         ('[!Window.IsModalDialogTopmost(videoosd) |' in reset or '[![Window.IsModalDialogTopmost(videoosd) +' in reset),
         f'{name}: the player controls go by themselves under it')
need('MODELESS' not in read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp') + read('xbmc/dialogs/GUIDialogHadesPicture.cpp'),
     'the window does not take the keys')
need(re.search(r'settingId == SETTING_VIDEO_HADES_DISPLAY\)\s*\{\s*Close\(\);\s*CGUIDialogHadesPicture::ShowNext\(', read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp')) is not None,
     'from the player it opens over its video settings')

# what a change does
ws = read('xbmc/windowing/gbm/WinSystemGbm.cpp')
on = body(ws, 'void CWinSystemGbm::OnSettingChanged(')
need(re.search(r'NoteDisplayValue\(setting\);\s*if \(IsPictureByHand\(setting->GetId\(\)\)\)\s*PictureByHandChanged\(\);', on),
     'a change is not noted for the display, or does not reach the picture')
need('DISPLAY_VALUES::Entries())\n    watched.insert(entry.setting);' in ws and 'PROFILES::Settings())\n    if (IsPictureByHand(id))\n      watched.insert(id);' in ws,
     'the window system does not hear of every setting of the picture by hand')
before = body(ws, 'bool CWinSystemGbm::OnSettingChanging(')
for call in ('FineOf(', 'ColoursOf(', 'CurvesOf('):
    need(f'return BY_HAND::{call}text->GetValue()).has_value();' in before, f'a text that {call}) cannot read is kept')
need('DisplayLutsFollow(key);\n  DisplayValuesFollow(key);' in ws, 'the values of a display do not follow it')
note = body(ws, 'void CWinSystemGbm::NoteDisplayValue(')
need('m_displayValuesShowing || key.empty() || key != m_displayValuesShown' in note, 'values are noted for a display that they are not of')
context = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
made = body(context, 'void CWinSystemGbmGLESContext::PictureByHandChanged(')
need('m_profileMappingsChanged = true;' in made and 'm_handChanges.fetch_add(1' in made, 'a change does not make the picture again')
need(context.count('BY_HAND::Into(') == 3, 'the shape is not given to the three mappings')
# native Dolby Vision in the shape of the screen: where nothing of it is lost by itself, by the one rule in both renderers
base = read('xbmc/cores/VideoPlayer/VideoRenderers/BaseRenderer.cpp')
into = body(base, 'bool CBaseRenderer::IntoShape(')
need('ACTIVEAREA::ForNative(' in into and 'known = ACTIVEAREA::WhyOf(found.why, nullptr) == ACTIVEAREA::Why::WHOLE;' in into,
     'a film whose bars are not known yet is placed in the shape')
place = body(base, 'void CBaseRenderer::ManageRenderArea()')
need('m_shaped = shape && (!asItIs || (stereo_mode == 0 && IntoShape(inputFrameRatio)));' in place and
     'if (!shape || !asItIs || stereo_mode != 0)\n    m_nativeFit =' in place,
     'native Dolby Vision is placed in the shape with none set, or in 3D')
painter = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
vaapi = read('xbmc/cores/VideoPlayer/VideoRenderers/HwDecRender/RendererVAAPIGLES.cpp')
need('  layer.fit = NativeFit();\n' in painter and '  layer.fit = NativeFit();\n' in vaapi,
     'a renderer does not say where the film of native Dolby Vision is')
need('dvbridge_render_own_size(geometry) || m_dvBridge->SourceScales(geometry)' in context,
     'a film moved at its own size is not drawn as one that is where it comes')
# ... and made smaller for it: off, for experts, and with nothing lowered where it does not keep up
dv = xml.get('videoscreen.hadesscreendv')
need(dv is not None and dv.get('type') == 'boolean' and dv.findtext('default') == 'false' and dv.findtext('level') == '3',
     'native Dolby Vision made smaller is not off, or not for experts')
need('!gfx.GetScreenShape().smaller  ? NativeFit::STAYS' in into and 'SmallerNotSmooth()             ? NativeFit::NOT_SMOOTH' in into,
     'the renderer does not ask whether native Dolby Vision may be made smaller')
need(read('xbmc/cores/VideoPlayer/VideoRenderers/DVBridgeGLES.cpp').count('SCREEN_SHAPE::NativeFit::SMALLER);') == 3,
     'the filter of a film made smaller is not of it alone')
level = body(context, 'int CWinSystemGbmGLESContext::DVStepLevel(')
need('if (CDVFrameLoad::IsSmaller(format))\n    return 0;' in level, 'a film made smaller loses fidelity where it does not keep up')
need('if (!m_dvSmaller.Found(format, step.why))' in body(context, 'void CWinSystemGbmGLESContext::DVStepReport('),
     'what is found of a film made smaller is not told')
need(context.count('CNativeFit::Ladder(') == 3, 'the frames of a film made smaller are not timed by their two rungs')
# (what the window of the shape shows, "Reset to defaults" takes back: the edges by their list, and the others by their name)
names = lambda text: set(re.findall(r'SETTING_VIDEOSCREEN_HADES[A-Z]+|\bEDGES\b|\bTYPED\b', text))
back = body(dialog, 'void CGUIDialogHadesPicture::BackToNormal(')
back = back[back.index('m_what == What::SCREEN'):back.index('m_what == What::COLOURS')]
left = names(body(dialog, 'void CGUIDialogHadesPicture::InitializeScreen(')) - names(back)
need(not left, f'"Reset to defaults" leaves something of the shape as it was: {sorted(left)}')

# the words that the code asks for
used = set()
for rel in ('xbmc/dialogs/GUIDialogHadesPicture.cpp', 'xbmc/windowing/gbm/PictureByHand.h', 'xbmc/windowing/gbm/PictureByHandKodi.h', 'xbmc/settings/PictureDefaults.h',
            'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp', 'xbmc/video/dialogs/GUIDialogVideoSettings.cpp', 'system/settings/settings.xml',
            'addons/skin.estuary/xml/DialogPlayerProcessInfo.xml'):
    used |= {int(n) for n in re.findall(r'(?<![\d.#])(66(?:7[3-9]|8\d)\d)(?!\d)', read(rel))}
used |= set(range(66807, 66815))
asked = {n for n in en if 66730 <= n <= 66899} - used
need(not asked, f"words that nobody asks for: {sorted(asked)}")
need(len(used) > 100, f'only {len(used)} words of the picture by hand are asked for')
for n in sorted(used):
    worded(n, 'asked for')
print(f'BY-HAND-SRC FAILED ({len(fails)})' if fails else 'BY-HAND-SRC PASSED')
sys.exit(1 if fails else 0)
