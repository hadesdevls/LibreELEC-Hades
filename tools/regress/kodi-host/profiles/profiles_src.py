#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# profiles_src.py <Kodi tree>: the picture profiles (xbmc/settings/HadesProfiles.h) in the source, what
# profiles_test.cpp cannot run: their settings (the last group of Dolby Vision, at the expert level, off by default,
# the text out of sight), the decision of each video in the video thread before its renderer is set up, every reader
# of the fifteen settings that a profile sets going through the profile of its video, the player information (the line
# with the values of the profile, the profile named, the button that puts back only what is saved) and kodi.log, the
# text refused where it is not read whole, the reset of Hades (the switch reset, the profiles kept), the question of
# the button, the overview page, the strings of the editor in English and Spanish, and (2.0) a number of a setting
# taken only on its step, offered as a list of a few steps and said with its unit, and where brighter than mastered
# starts and how much it gives sent to the bridge right after it.
# Prints FAIL lines and PROFILES-SRC PASSED or FAILED (n) last.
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
    else:
        print('ok   ' + text)


def read(rel):
    p = os.path.join(K, rel)
    return open(p, encoding='utf-8').read() if os.path.isfile(p) else ''


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    if a < 0:
        return ''
    b = text.find('\n}\n', a)
    return text[a:b] if b > 0 else ''


# ---- the settings
root = ET.fromstring(read('system/settings/settings.xml') or '<settings/>')
cat = root.find(".//section[@id='system']/category[@id='dolbyvision']")
groups = cat.findall('group') if cat is not None else []
last = groups[-1] if groups else None
ids = [s.get('id') for s in last.findall('setting')] if last is not None else []


def setting(sid):
    return last.find(f"setting[@id='{sid}']") if last is not None else None


on, edit, text = setting('videoscreen.hadesprofiles'), setting('videoscreen.hadesprofilesedit'), \
    setting('videoscreen.hadesprofilestext')
need(last is not None and last.get('label') == '60570' and
     ids == ['videoscreen.hadesprofiles', 'videoscreen.hadesprofilesedit', 'videoscreen.hadesprofilestext'],
     'the switch, the editor and the text of the profiles are the last group of Dolby Vision (#60570)')
need(on is not None and on.get('type') == 'boolean' and on.findtext('default') == 'false' and on.findtext('level') == '3'
     and edit is not None and edit.get('type') == 'action' and edit.findtext('level') == '3',
     'the switch is off by default and, with the editor, at the expert level')
need(text is not None and text.get('type') == 'string' and text.findtext('level') == '4' and
     not (text.findtext('default') or '') and text.find('control') is None,
     'the text is out of sight (level 4, no control) and empty by default: no profile by default')

# ---- the decision of each video, in the video thread, before its renderer is set up
vpv = read('xbmc/cores/VideoPlayer/VideoPlayerVideo.cpp')
op = body(vpv, 'CVideoPlayerVideo::EOutputState CVideoPlayerVideo::OutputPicture(')
d, c = op.find('KODI::SETTINGS::PROFILES::DecideFor(video, ProfileFactsOf(*pPicture, m_hints));'), \
    op.find('m_renderManager.Configure(')
need(0 <= d < c and re.search(r'if \(!m_profilesDecided \|\| video != m_profilesVideo\)', op) is not None and
     'video = pPicture->doviVideo ? pPicture->doviVideo : DVBRIDGE::VideoNumber();' in op,
     'the profile of each video is decided with its first picture, before its renderer is set up')
facts = body(vpv, 'KODI::SETTINGS::PROFILES::Facts ProfileFactsOf(')
need('f.peak = P::PeakOfPq(pq);' in facts and 'av_dovi_get_color(metadata)->source_max_pq' in facts and
     'metadata->color_offset <= size - sizeof(AVDOVIColorMetadata)' in facts and
     'av_q2d(picture.displayMetadata.max_luminance)' in facts and 'CDrivenDisplay::Get()' in facts,
     'the peak of Dolby Vision is its source display, read within its metadata; else the mastering display; '
     'the display is the one driven')

# ---- every reader of the fifteen settings goes through the profile of its video
ws = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
READS = {
    # (the trim pass of SDR: an HDR display has its own, HADESDVTRIMPASSHDR, read twice below)
    'HADESDVCM40': ('ProfileInt', 1), 'HADESDVNOTRIMS': ('ProfileBool', 3), 'HADESDVTRIMPASS': ('ProfileBool', 1),
    'HADESDVBLACKLIFT': ('ProfileInt', 1), 'HADESDVEXPAND': ('ProfileInt', 2), 'HADESDVLLCURVE': ('ProfileInt', 1),
    'HADESDVHDR10CURVE': ('ProfileInt', 2),
    # (2.0)
    'HADESDVTRIMPASSHDR': ('ProfileBool', 2), 'HADESDVBRIGHTER': ('ProfileInt', 1), 'HADESDVSDRCURVE': ('ProfileInt', 1),
    # (2.0, where brighter than mastered starts and how much of its rise it gives: DVBrighterShape())
    'HADESDVBRIGHTERSTART': ('ProfileInt', 1), 'HADESDVBRIGHTERAMOUNT': ('ProfileInt', 1),
}
for name, (how, n) in READS.items():
    const = 'CSettings::SETTING_VIDEOSCREEN_' + name
    through = len(re.findall(how + r'\(\s*\w+,\s*' + re.escape(const) + r',', ws))
    direct = len(re.findall(r'(?:GetInt|GetBool)\(' + re.escape(const) + r'\)|BoolSetting\(\w+, ' + re.escape(const) +
                            r'\b|integer\(' + re.escape(const) + r'\)', ws))
    need(through == n and direct == 0,
         f'videoscreen.{name.lower()}: read {n} time(s) through the profile of the video, never as saved '
         f'(found {through} and {direct})')
TRADES = 'void CWinSystemGbmGLESContext::SceneTrades('
for name, head, taken in (
        ('HADESHDR10BRIGHTNESS', TRADES,
         r'\);\n\s*const int brightness = brightnessOf\.value_or\(m_sceneBrightness\.load\(std::memory_order_relaxed\)\);'),
        ('HADESHDR10HIGHLIGHTS', TRADES,
         r'\);\n\s*const int highlights = highlightsOf\.value_or\(m_sceneHighlights\.load\(std::memory_order_relaxed\)\);'),
        ('HADESHDR10SPECKS', 'float CWinSystemGbmGLESContext::SceneLeaveOut(',
         r'\);\n\s*const bool specks = profile \? \*profile != 0 : m_sceneSpecks\.load\(std::memory_order_relaxed\);')):
    need(re.search(r'PROFILES::Override\(\s*CSettings::SETTING_VIDEOSCREEN_' + name +
                   r', (?:video|DVBRIDGE::VideoNumber\(\))' + taken, body(ws, head)) is not None,
         f'videoscreen.{name.lower()}: its scene trade takes the value of the profile of the video of now')
need('return picture.doviVideo ? picture.doviVideo : DVBRIDGE::VideoNumber();' in body(ws, 'unsigned int ProfileVideoOf(')
     and 'PROFILES::Override(id, video)' in body(ws, 'int ProfileInt(')
     and 'PROFILES::Override(id, video)' in body(ws, 'bool ProfileBool('),
     'a picture is read by the profile of its own video, the number it was decoded with')
others = []
for top, _, files in os.walk(os.path.join(K, 'xbmc')):
    for f in files:
        if f.endswith(('.cpp', '.h')) and not f.startswith('WinSystemGbmGLESContext'):
            t = open(os.path.join(top, f), encoding='utf-8', errors='replace').read()
            if re.search(r'(?:GetInt|GetBool)\(CSettings::SETTING_VIDEOSCREEN_(?:HADESDVCM40|HADESDVNOTRIMS|HADESDVTRIMPASS|'
                         r'HADESDVBLACKLIFT|HADESDVEXPAND|HADESDVLLCURVE|HADESDVHDR10CURVE|HADESHDR10BRIGHTNESS|'
                         r'HADESHDR10HIGHLIGHTS|HADESHDR10SPECKS|HADESDVTRIMPASSHDR|HADESDVBRIGHTER|'
                         r'HADESDVSDRCURVE|HADESDVBRIGHTERSTART|HADESDVBRIGHTERAMOUNT)\)', t):
                others.append(f)
need(not others, f'no other source reads them as saved{": " + ", ".join(others) if others else ""}')
# (2.0) where brighter than mastered starts and how much of its rise it gives go to the bridge right after it, at
# each place that sends it
pairs = len(re.findall(r'->SetBrighter\(m_dvEngine\.brighter\);\n\s*m_dvBridge->SetBrighterShape\('
                       r'm_dvEngine\.brighterStart, m_dvEngine\.brighterHeld\);', ws))
need(pairs == ws.count('->SetBrighter(') == 2,
     f'where brighter than mastered starts and how much it gives go to the bridge right after it, at each of its '
     f'{ws.count("->SetBrighter(")} places (found {pairs})')

# ---- the player information and kodi.log
need(re.search(r'const std::vector<PIC::Changed> changed = changedFor\(true\);\n\s*info\["hades\.pic\.changed"\] = PIC::Line\(changed',
               ws) is not None and
     re.search(r'return effective \? KODI::SETTINGS::PROFILES::EffectiveValueOf\(\*s, video\)\s*: PIC::ValueOf\(\*s\);', ws)
     is not None,
     'the line of the player information has the values that the profile gives')
need(re.search(r'for \(const PIC::Changed& c : changedFor\(false\)\)\n\s*ids \+= ', ws) is not None,
     'its button puts back only what is saved away from its default')
need('info["hades.pic.profile"] = decision && decision->profile >= 0 ? decision->name : "";' in ws and
     '{"hades.pic.profile", ""}' in ws,
     'the profile of the video is published by its name, and cleared with the others')
lr = read('xbmc/cores/VideoPlayer/VideoRenderers/LinuxRendererGLES.cpp')
need('return KODI::SETTINGS::PROFILES::EffectiveValueOf(*s, video);' in body(lr, 'void CLinuxRendererGLES::LogPictureSettings('),
     'the settings that kodi.log says when a video is set up have the values of its profile')

# ---- the text, the callback, the reset
pk = read('xbmc/settings/HadesProfilesKodi.cpp')
# (2.0) a number of a setting: taken only on its step, as the settings window offers it; offered as a list where it
# has a few steps (where brighter than mastered starts, how much of its rise it gives), typed only on its step
# else; said with the unit of its spinner
need(re.search(r'return !si->GetTranslatableOptions\(\)\.empty\(\) \|\| si->GetStep\(\) <= 1 \|\|\n'
               r'\s*\(value - si->GetMinimum\(\)\) % si->GetStep\(\) == 0;', body(pk, 'bool ValidFor(')) is not None,
     'a profile takes a number of a setting only on the step of the setting')
cv = body(pk, 'std::optional<int> ChooseValue(')
need('if (step > 1 && count >= 2 && count <= STEPPED_LIST)' in cv and
     'return chosen < 0 ? std::nullopt : std::optional<int>(si->GetMinimum() + chosen * step);' in cv and
     'if (!value || !ValidFor(settings, id, *value))' in cv,
     'the editor offers a number of a few steps as a list of them, and takes a number typed only on its step')
need('return StringUtils::Format(Label(spinner->GetFormatLabel()), value);' in body(pk, 'std::string ValueName('),
     'a number is said with the unit of its spinner, as the settings window says it')
ch = body(pk, 'bool CProfilesSettings::OnSettingChanging(')
need(re.search(r'if \(Parse\(std::static_pointer_cast<const CSettingString>\(setting\)->GetValue\(\), &why\)\)\n\s*return true;', ch)
     is not None and ch.rstrip().endswith('return false;'),
     'a text that the profiles do not read whole is refused (Kodi keeps the one before)')
st = read('xbmc/settings/Settings.cpp')
need(re.search(r'RegisterCallback\(\s*&KODI::SETTINGS::PROFILES::CProfilesSettings::GetInstance\(\),\s*'
               r'\{KODI::SETTINGS::PROFILES::SETTING_EDIT, KODI::SETTINGS::PROFILES::SETTING_TEXT\}\);', st) is not None and
     'UnregisterCallback(\n      &KODI::SETTINGS::PROFILES::CProfilesSettings::GetInstance());' in st,
     'the callback of the profiles is registered for the editor and the text, and unregistered')
ds = read('xbmc/settings/DisplaySettings.cpp')


def reset_list(name):
    m = re.search(r'constexpr std::string_view %s\[\] = \{(.*?)\n\};' % name, ds, re.S)
    return re.findall(r'"([^"]+)"', re.sub(r'//[^\n]*', '', m.group(1))) if m else []


need('videoscreen.hadesprofiles' in reset_list('HADES_RESET') and
     'videoscreen.hadesprofilestext' in reset_list('HADES_RESET_KEPT') and
     'videoscreen.hadesprofilesedit' in reset_list('HADES_RESET_KEPT'),
     'the reset of Hades turns the profiles off and keeps them')

# ---- the question of the button, the overview page
vs = body(read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp'), 'void CGUIDialogVideoSettings::RestorePictureDefaults(')
need('home->GetProperty("hades.pic.profile").asString()' in vs and 'GetHadesString(60661, 52661)' in vs and
     'text += "[CR][CR]" + profileNote;' in vs and 'ShowOKDialogText(' in vs,
     'the question of the button says that the profile goes on setting its values')
need('$INFO[Window(Home).Property(hades.pic.profile), ($ADDON[skin.estuary 52576]: ,)]' in
     read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml'),
     'the overview page names the profile after the line')

# ---- the strings of the profiles: in the core, in Estuary (the core id less 8000), the same English, in Spanish


def entries(rel):
    return dict((int(a), (b, c)) for a, b, c in re.findall(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$',
                                                       read(rel), re.M))


def ours(i):
    return 60570 <= i <= 60589 or 60636 <= i <= 60699


core = entries('addons/resource.language.en_gb/resources/strings.po')
est = {l: entries(f'addons/skin.estuary/language/resource.language.{l}/strings.po') for l in ('en_gb', 'es_es', 'es_ar', 'es_mx')}
defined = {i for i in core if ours(i)}
# used: the editor (its texts and its table of the kinds of video), the settings, the question of the button, the
# overview page (its Estuary id)
used = {int(x) for x in re.findall(r'\b(6\d{4})\b', pk) if ours(int(x))}
used |= {int(x) for x in re.findall(r'(?:label|help)="(\d+)"', ET.tostring(last).decode() if last is not None else '')}
used |= {int(x) for x in re.findall(r'GetHadesString\((\d+), \d+\)', vs) if ours(int(x))}
used |= {int(x) + 8000 for x in re.findall(r'\$ADDON\[skin\.estuary (\d+)\]',
                                             read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml')) if ours(int(x) + 8000)}
bad = [f'#{i} not in the core' for i in sorted(used - defined)] + [f'#{i} used nowhere' for i in sorted(defined - used)]
for i in sorted(defined & used):
    e = i - 8000
    for l, t in est.items():
        if e not in t or t[e][0] != core[i][0] or (l != 'en_gb' and not t[e][1]):
            bad.append(f'#{i}->#{e} {l}')
need(len(used) >= 50 and not bad, f'the {len(used)} strings of the profiles, each one used, are in the core and in '
     f'Estuary, translated{": " + ", ".join(bad[:10]) if bad else ""}')

print('PROFILES-SRC', 'PASSED' if not fails else f'FAILED ({len(fails)})')
sys.exit(1 if fails else 0)
