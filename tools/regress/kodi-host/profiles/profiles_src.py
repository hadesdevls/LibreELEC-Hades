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
d, c = op.find('KODI::SETTINGS::PROFILES::DecideFor(video, facts);'), \
    op.find('m_renderManager.Configure(')
need(0 <= d < c and re.search(r'if \(!m_profilesDecided \|\| video != m_profilesVideo\)', op) is not None and
     'video = pPicture->doviVideo ? pPicture->doviVideo : DVBRIDGE::VideoNumber();' in op,
     'the profile of each video is decided with its first picture, before its renderer is set up')
compact = ' '.join(re.sub(r'//[^\n]*', '', op).split())
need('const auto [decodedInterlaced, stereoChanged] = m_processInfo.GetPictureFlags(pPicture->stereoMode);' in compact and
     'if (decodedInterlaced && !m_filmCadence)' in compact and
     'auto facts = ProfileFactsOf(*pPicture, m_hints); '
     'const float rate = m_profileRateFallback || m_hints.hadesStills || m_hints.vfr '
     '? 0.0f : static_cast<float>(config_framerate); '
     'facts.video = KODI::SETTINGS::PROFILES::FirstPicture( '
     'pPicture->iWidth, pPicture->iHeight, rate, m_filmCadence, '
     'decodedInterlaced || m_hints.interlaced || (pPicture->iFlags & DVP_FLAG_INTERLACED), '
     'm_hints.progressive || m_hints.softTelecine);' in compact and
     op.find('facts.video = ') < op.find('m_renderManager.Configure('),
     'the first decision uses the decoded dimensions, initial renderer rate, film cadence and scan')
process = read('xbmc/cores/VideoPlayer/Process/ProcessInfo.cpp')
flags = ' '.join(body(process, 'CProcessInfo::PictureFlags CProcessInfo::GetPictureFlags(').split())
need('std::unique_lock lock(m_videoCodecSection); return {m_videoIsInterlaced, m_videoStereoMode != stereoMode};'
     in flags and compact.count('m_processInfo.GetPictureFlags(') == 1 and
     'm_processInfo.GetVideoInterlaced(' not in compact and 'm_processInfo.GetVideoStereoMode(' not in compact and
     'if (stereoChanged) { m_processInfo.SetVideoStereoMode(pPicture->stereoMode); '
     'const bool twoViews = KODI::UTILS::STEREO3D::IsStereo(pPicture->stereoMode); '
     'KODI::SETTINGS::PROFILES::SetTwoViews(twoViews); ' in compact and
     # (3.0.1: and the picture of one eye, for the player information, before the GUI is told too)
     'twoViews ? KODI::UTILS::STEREO3D::ViewSize( KODI::UTILS::STEREO3D::PackingOf(pPicture->stereoMode), ' in compact and
     'SetVideoEyeSize(eye.width, eye.height); '
     'm_messageParent.Put(std::make_shared<CDVDMsg>(CDVDMsg::PLAYER_AVCHANGE)); }' in compact and
     'm_hints.progressive && (m_filmCadence || (!decodedInterlaced && '
     '!(pPicture->iFlags & DVP_FLAG_INTERLACED)))' in compact,
     'one read per picture supplies its scan and keeps the stereo notification and progressive test')
# (3.0) whether it is shown in 3D: with the first picture as far as it is known, and told whenever it changes
need('m_hints.progressive || m_hints.softTelecine); facts.SetViews(KODI::UTILS::STEREO3D::IsStereo(pPicture->stereoMode), '
     'CServiceBroker::GetGUI()->GetStereoscopicsManager().StartsIn3D()); '
     'KODI::SETTINGS::PROFILES::DecideFor(video, facts);' in compact,
     'the first decision knows whether the video is going to be shown in 3D')
manager = read('xbmc/guilib/StereoscopicsManager.cpp')
flat = lambda text: ' '.join(re.sub(r'//[^\n]*', '', text).split())
apply3d = flat(body(manager, 'void CStereoscopicsManager::ApplyStereoMode('))
tell = flat(body(manager, 'void CStereoscopicsManager::TellShownIn3D() const'))
need(0 <= apply3d.find('GetGfxContext().SetStereoMode(mode);') < apply3d.find('TellShownIn3D();') and
     'CServiceBroker::GetGUI()->GetStereoscopicsManager().OnStreamChange(); '
     'CServiceBroker::GetGUI()->GetStereoscopicsManager().TellShownIn3D();' in
     flat(read('xbmc/application/ApplicationPlayerCallback.cpp')) and
     'if (appPlayer && appPlayer->IsPlayingVideo()) KODI::SETTINGS::PROFILES::SetShownIn3D('
     'KODI::GUILIB::STEREO_OUTPUT::TwoEyes(GetStereoMode()));' in tell,
     'the profiles are told of 3D when its mode changes and after each change of the streams, while a video plays')
# ---- the light of 3D ("Brighter in 3D"): only while the video is shown in 3D, on what goes out, after the user's own
hand = flat(body(read('xbmc/windowing/gbm/PictureByHandKodi.cpp'), 'int BrighterIn3D(unsigned int video)'))
steps = flat(body(read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp'),
                  'const dvbridge_lut_chain* CWinSystemGbmGLESContext::LutFor('))
need(hand.startswith('if (!KODI::SETTINGS::PROFILES::ShownIn3D(video)) return 0; return std::clamp(OfFilm(') or
     'if (!KODI::SETTINGS::PROFILES::ShownIn3D(video)) return 0; return std::clamp(OfFilm(' in hand,
     'nothing of it outside 3D; the value of the profile of the video before that of the settings')
need(0 <= steps.find('if (!take.lut) dvbridge_fine_centre(&fine);') <
     steps.find('const int raised = take.lut || output == Output::SDR_IN_HDR ? BY_HAND::BrighterIn3D(video) : 0; '
                'BY_HAND::RaiseFor3D(fine, raised);') <
     steps.find('if (!dvbridge_fine_neutral(&fine) || !dvbridge_colour_neutral(&colour)'),
     'the light of 3D goes over the fine adjustment, where Hades has the picture, and an SDR one inside HDR has it too')
opened = body(vpv, 'void CVideoPlayerVideo::OpenStream(CDVDStreamInfo& hint,')
need(re.search(r'm_profileRateFallback = false;\s+if\( m_fFrameRate > 120 \|\| m_fFrameRate < 5 \)\s+'
               r'\{.*?m_fFrameRate = 25;\s+m_profileRateFallback = true;\s+\}', opened, re.S) is not None,
     'a rejected rate does not count as 25 fps and the flag resets for each stream')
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
on_import = body(pk, 'void ImportProfiles(')
failed = on_import.partition('case FILES::Outcome::FAILED:')[2]
need('settings.SetString(SETTING_TEXT, previous) && settings.GetString(SETTING_TEXT) == previous'
     in on_import and 'if (result.restorationFailed)' in failed and
     'profiles = Saved(settings, nullptr);' in failed and 'Tell(VideoLabel(65837));' in failed and
     'FileText(60796)' not in failed and failed.find('Tell(VideoLabel(65837));') < failed.find('break;'),
     'a failed restore reloads the actual profiles and warns before leaving the import dialog')
editor = body(pk, 'size_t EditProfile(')
need('const int settingsAt = static_cast<int>(items.size());\n    for (const Set& s : p.sets)' in editor and
     'else if (chosen >= settingsAt && chosen < addAt)' in editor and
     'const size_t at = static_cast<size_t>(chosen - settingsAt);' in editor,
     'the four video conditions do not shift the settings they edit')
need(all('if (chosen == %d)\n      changed = %s;' % (i, expression) in editor
         for i, expression in enumerate(['ChooseSize(next.video.width, true)', 'ChooseSize(next.video.height, false)',
                                         'ChooseRate(next.video.milliFps)', 'ChooseScan(next.video.scan)'], 4)) and
     all('items.push_back(VideoLabel(%d)' % i in editor for i in range(65830, 65834)) and
     'AskNumber(heading, 1, MAX_PIXELS,' in body(pk, 'bool ChooseSize(') and
     'for (const int rate : PLAYBACK_RATES)' in body(pk, 'bool ChooseRate(') and
     'static_cast<Scan>(chosen)' in body(pk, 'bool ChooseScan('),
     'the controls edit the corresponding video conditions using the file reader limits')
summary = body(pk, 'std::string Summary(')
need('p.video.width ? std::to_string(p.video.width)' in summary and
     'p.video.height ? std::to_string(p.video.height)' in summary and
     'RateText(p.video.milliFps)' in summary and 'format += " " + ScanName(p.video.scan);' in summary,
     'the list shows the video conditions next to the format')
cv = body(pk, 'std::optional<int> ChooseValue(')
need('if ((step > 1 && count >= 2 && count <= STEPPED_LIST) || si->GetMinimum() < 0)' in cv and
     'return chosen < 0 ? std::nullopt : std::optional<int>(si->GetMinimum() + chosen * step);' in cv and
     'if (!value || !ValidFor(settings, id, *value))' in cv,
     'the editor offers a number of a few steps, or one that can be under zero, as a list of them, and takes a number '
     'typed only on its step')
need('return StringUtils::Format(Label(spinner->GetFormatLabel()), value);' in body(pk, 'std::string ValueName('),
     'a number is said with the unit of its spinner, as the settings window says it')
ch = body(pk, 'bool CProfilesSettings::OnSettingChanging(')
need(re.search(r'if \(Parse\(std::static_pointer_cast<const CSettingString>\(setting\)->GetValue\(\), &why\)\)\n\s*return true;', ch)
     is not None and ch.rstrip().endswith('return false;'),
     'a text that the profiles do not read whole is refused (Kodi keeps the one before)')
st = read('xbmc/settings/Settings.cpp')
need(re.search(r'RegisterCallback\(\s*&KODI::SETTINGS::PROFILES::CProfilesSettings::GetInstance\(\),\s*'
               r'\{KODI::SETTINGS::PROFILES::SETTING_ON, KODI::SETTINGS::PROFILES::SETTING_EDIT,\s*'
               r'KODI::SETTINGS::PROFILES::SETTING_TEXT, KODI::SETTINGS::PROFILES::SETTING_PEAK_COPY\}\);',
               st) is not None and
     'UnregisterCallback(\n      &KODI::SETTINGS::PROFILES::CProfilesSettings::GetInstance());' in st,
     'the callback of the profiles is registered for the switch, the editor, the text and the copy of a peak, and '
     'unregistered')
ds = read('xbmc/settings/DisplaySettings.cpp')


def reset_list(name):
    m = re.search(r'constexpr std::string_view %s\[\] = \{(.*?)\n\};' % name, ds, re.S)
    return re.findall(r'"([^"]+)"', re.sub(r'//[^\n]*', '', m.group(1))) if m else []


need('videoscreen.hadesprofiles' in reset_list('HADES_RESET') and
     'videoscreen.hadesprofilestext' in reset_list('HADES_RESET_KEPT') and
     'videoscreen.hadesprofilesedit' in reset_list('HADES_RESET_KEPT'),
     'the reset of Hades turns the profiles off and keeps them')

# (one peak brightness copied from a setting to another, HadesProfilesKodi.cpp CopyPeak(): beside them, not in the
# editor of the profiles)
copy = [s for g in groups for s in g.findall('setting') if s.get('id') == 'videoscreen.hadespeakcopy']
before = [s.get('id') for s in groups[0].findall('setting')][-2:] if groups else []
act = body(pk, 'void CProfilesSettings::OnSettingAction(')
need(len(copy) == 1 and before == ['videoscreen.hadesdvcm40peak', 'videoscreen.hadespeakcopy'] and
     (copy[0].get('type'), copy[0].get('label'), copy[0].get('help')) == ('action', '60805', '66632') and
     copy[0].findtext('level') == '3' and copy[0].find('control').get('type') == 'button' and
     copy[0].find('dependencies') is None and
     '"videoscreen.hadespeakcopy";' in read('xbmc/settings/HadesProfilesKodi.h') and
     'videoscreen.hadespeakcopy' in reset_list('HADES_RESET_KEPT') and
     'setting->GetId() == SETTING_PEAK_COPY)\n    CopyPeak();' in act,
     'the copy of a peak brightness is a button under the peaks, expert, that the reset accounts for')
win = body(read('xbmc/settings/windows/GUIWindowSettingsCategory.cpp'), 'void CGUIWindowSettingsCategory::OnClick(')
need(0 <= win.find('CGUIDialogSettingsManagerBase::OnClick(pSettingControl);') < win.find('OfferPeak(setting->GetId());') and
     win.find('setting->ToString() != before') >= 0 and 'OfferPeak' not in body(pk, 'void CProfilesSettings::OnSettingChanged('),
     'the peak of another mode is offered by the window, once the setting has been written')

# ---- the question of the button, the overview page
vs = body(read('xbmc/video/dialogs/GUIDialogVideoSettings.cpp'), 'void CGUIDialogVideoSettings::RestorePictureDefaults(')
need('home->GetProperty("hades.pic.profile").asString()' in vs and 'GetHadesString(60661, 52661)' in vs and
     'text += "[CR][CR]" + profileNote;' in vs and 'ShowOKDialogText(' in vs,
     'the question of the button says that the profile goes on setting its values')


def names_and_reasons(panel):
    prefix = '$INFO[Window(Home).Property(hades.pic.reason),    $ADDON[skin.estuary 52576]  ,]'
    name = '$INFO[Window(Home).Property(hades.pic.profile),    ,]'
    changed = '$ADDON[skin.estuary 54448] $INFO[Window(Home).Property(hades.pic.changed)]'
    more = '+ $INFO[Window(Home).Property(hades.sum.more)] $ADDON[skin.estuary 52737]'
    plain = '$ADDON[skin.estuary 52576]  $INFO[Window(Home).Property(hades.pic.reason)]'
    lines = [n.text for n in panel.iter('label')]
    return all(lines.count(row + name) == 1 for row in (changed + prefix, more + prefix, plain))


need('{"hades.pic.reason", ""}' in ws and
     'info["hades.pic.reason"] = KODI::SETTINGS::PROFILES::ProfileReason(*decision, word);' in ws,
     'the description uses the same decision and clears with the rest of the picture data')
need('if (id != 413 && id != 66350) return EstuaryWord(id, english); '
     'const auto& label = CServiceBroker::GetResourcesComponent().GetLocalizeStrings().Get(id); '
     'return label.empty() ? english : label; }; '
     'info["hades.pic.reason"] = KODI::SETTINGS::PROFILES::ProfileReason(*decision, word);' in ' '.join(ws.split()),
     'manual selection and preview use core translations while the rule uses the skin')


def explanations(path):
    panel = ET.fromstring(read(path) or '<window/>')
    labels = [c for c in panel.iter('control') if c.get('type') == 'label' and
              'Property(hades.pic.reason)' in (c.findtext('label') or '')]
    if not names_and_reasons(panel):
        return False

    # nothing of a long line is lost: it takes the two lines there are, or it moves
    def whole(c):
        two = c.findtext('wrapmultiline') == 'true' and int(c.findtext('height')) >= 60
        return two or c.findtext('scroll') == 'true'
    if len(labels) != 3 or not all(
            'String.IsEmpty(Window(Home).Property(hades.sum.todo)) +' in (c.findtext('visible') or '') and whole(c)
            for c in labels):
        return False
    rows = {c.findtext('visible'): c for c in labels}
    if len(rows) != 3:
        return False

    def text(when):
        return rows[when].findtext('label') if when in rows else ''
    empty = 'String.IsEmpty(Window(Home).Property(hades.'
    # (what to do comes first, and then the setting that puts it right, which has its button beside)
    clear = empty + 'sum.todo)) + ' + empty + 'fix.name)) + '
    changed = empty + 'pic.changed))'
    more = empty + 'sum.more))'
    zero = 'String.IsEqual(Window(Home).Property(hades.sum.more),0)'
    why, first = empty + 'pic.reason))', text(clear + '!' + changed)
    # the changes, and after them the reason and the name of the profile
    return (0 <= first.find('Property(hades.pic.changed)') < first.find('Property(hades.pic.reason)') <
            first.find('Property(hades.pic.profile)') and
            'Property(hades.sum.more)' in text(clear + changed + ' + !' + more + ' + !' + zero) and
            'Property(hades.pic.profile)' in text(clear + changed + ' + [' + more + ' | ' + zero + '] + !' + why))


for layout in ('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml', 'system/hades/DialogHadesPlayerInfo.xml'):
    need(explanations(layout), f'{layout} keeps notices first and explains matches with and without changes')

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
