#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# playpage_src.py <Kodi tree>: the playback page of the player information, its buttons and the line over the video in
# the source, what playpage_test.cpp cannot run: the player counts a stall and a new synchronisation where it decides
# them, and gives what its cache counted with each state of the playback; the origin of a video is told from its
# address, never asked of the network; it is all looked at twice a second at most, on the pass of what is published,
# and put into words for the page alone; the keys of the page are always set, so that none is left of another video;
# a remedy is a setting that the chosen level shows, asked in a dialog, under the lock of the settings, and named in
# the language of the interface; the report asks for nothing that names the video, a person or a place; the line over
# the video is off by default, follows the picture and gives way on the pass that draws it; the two settings are
# there, off, and go back with the rest; the pages of Hades open first only where that is asked and they load; and
# every name of the page has words in every language of the interface.
# Prints FAIL lines and PLAYPAGE-SRC PASSED or FAILED (n) last.
import glob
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


def code(text):
    # the code of a file, without its comments and with one space between words
    text = re.sub(r'/\*.*?\*/', ' ', text, flags=re.S)
    text = re.sub(r'(?m)(^|\s)//.*$', ' ', text)
    return re.sub(r'\s+', ' ', text)


def body(text, head):
    # the body of a function whose definition starts with head (to its first closing brace at the start of a line)
    a = text.find(head)
    b = text.find('\n}\n', a)
    return code(text[a:b]) if a >= 0 and b > 0 else ''


PLAYER = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
GBM = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
WATCH = read('xbmc/utils/PlaybackWatch.cpp')
ACTIONS = read('xbmc/dialogs/HadesPanelActions.cpp')
LINE = read('xbmc/dialogs/GUIDialogHadesMiniInfo.cpp')
OWN = read('xbmc/dialogs/GUIDialogPlayerProcessInfo.cpp')

# ---- the player
speed = body(PLAYER, 'void CVideoPlayer::HandlePlaySpeed()')
wait = body(PLAYER, 'void CVideoPlayer::OnInputWait(')
state = body(PLAYER, 'void CVideoPlayer::UpdatePlayState(double timeout)')
publish = body(PLAYER, 'void CVideoPlayer::PublishSourceRead(')
stalls = len(re.findall(r'SetCaching\(CACHESTATE_FULL\); m_sourceRead\.outOfData\+\+;', speed + ' ' + wait))
stalls += len(re.findall(r'"Stream stalled, start buffering.*?m_sourceRead\.outOfData\+\+;', speed))
need(stalls == 3 and code(PLAYER).count('m_sourceRead.outOfData++') == 3,
     'the player counts that it ran out of data in its three places, where it stops for it')
need(re.search(r'mode\.audioResync = true; if \(m_messenger\.PutOwnSeek\(mode\)\) m_sourceRead\.resyncs\+\+;', speed) is not None and
     code(PLAYER).count('m_sourceRead.resyncs++') == 1, 'and a new synchronisation where it asks for one and gets it')
need('PublishSourceRead(cached ? &status : nullptr, queueTime);' in state and
     state.index('PublishSourceRead(') < state.index('if (cached)'),
     'what the cache counted is given with each state of the playback, with a cache or without one')
need('read.counted = status && status->sourceCounted;' in publish and
     'read.forward = read.left = -1;' in publish and 'SetSourceRead(read);' in publish,
     'and says when it is not known')
need('m_pInputStream->IsEOF() ? length : m_pInputStream->Seek(0, SEEK_CUR);' in publish and publish.count('Seek(') == 1,
     'a file that has ended is not asked for its place, which would take its end away')
look = body(WATCH, 'void CPlaybackWatch::Look(')
need('read.looks++;' in publish and 'arrived.looked = source.looks != m_looks; m_looks = source.looks;' in look and
     'arrived.waiting = source.waiting || cache.IsSeeking();' in look,
     'a player that its source holds is known by that it does not look')
need('m_sourceRead.origin = SourceOrigin(m_item);' in body(PLAYER, 'bool CVideoPlayer::OpenInputStream()'),
     'the origin is told as the video opens')
origin = code(read('xbmc/utils/SourceOrigin.h')) + body(PLAYER, 'KODI::UTILS::CONNECTION::Origin SourceOrigin(')
need('OriginOf(' in origin and not re.search(r'getaddrinfo|gethost|CDNSNameCache|LookupInHost|Ping|CCurlFile|connect\(',
                                             origin),
     'from its address: nothing is asked of the network')

# ---- the pass
info = body(GBM, 'void CWinSystemGbmGLESContext::PublishDVInfo(bool force)')
need('if (!force) WatchPlayback(info, now);' in info and
     0 <= info.find('m_dvPublishTime = now;') < info.find('WatchPlayback(info, now);') <
     info.find('PublishPlaybackSummary(info, now);') and code(GBM).count('WatchPlayback(info, now)') == 1,
     'the playback is looked at on the pass of what is published, twice a second at most')
page = body(GBM, 'void CWinSystemGbmGLESContext::PublishPlayerInfo(')
need('CPlaybackWatch::Declare(info);' in page, 'the keys of the page are set, empty, each time')
at = page.find('if (publishing.values) { KODI::UTILS::CPlaybackWatch::Get().Publish(info);')
need(at > page.find('const Summary summary = Decide(input);') > 0 and page.count('Get().Publish(info)') == 1,
     'and put into words for the page, where its values are published')
need('REMEDY::For(summary.code, summary.arg, summary.todo,' in page[at:] and
     'if (const auto labels = CHadesPanelActions::LabelsOf(remedy); !labels.name.empty())' in page[at:],
     'the remedy is that of the sentence, and is offered where it can be used')
need('Meter().Now() == KODI::UTILS::CONNECTION::State::SHORT;' in page and
     page.index('input.sourceShort =') < page.index('Decide(input)'), 'the sentence knows of a slow source')
declared = set(re.findall(r'"(hades\.(?:conn|ev)\.[a-z0-9.]+)"', body(WATCH, 'void CPlaybackWatch::Declare(')) +
               re.findall(r'"(hades\.ev\.\d\.\w+)"', WATCH))
published = set(re.findall(r'"(hades\.(?:conn|ev)\.[a-z0-9.]+)"', WATCH))
drawn = set()
for f in glob.glob(os.path.join(K, 'addons/skin.estuary/xml/*.xml')) + glob.glob(os.path.join(K, 'system/hades/*.xml')):
    drawn |= set(re.findall(r'Property\((hades\.(?:conn|ev)\.[a-z0-9.]+)\)', open(f, encoding='utf-8').read()))
# (the reason of each event is there for the windows that have the room for it)
free = {'hades.ev.%d.why' % n for n in range(1, 9)}
need(len(declared) == 48 and declared == published and free < declared and declared - drawn <= free and drawn <= declared,
     'the %d keys that are declared are those published and those drawn%s' % (
         len(declared), ''.join(' ' + k for k in sorted(declared ^ published | (declared ^ drawn) - free))))

# ---- the buttons
usable = body(ACTIONS, 'std::shared_ptr<CSetting> Usable(')
remedy = body(ACTIONS, 'void CHadesPanelActions::Remedy()')
need('!setting->IsVisible()' in usable and '!setting->IsEnabled()' in usable and
     'setting->GetLevel() > CViewStateSettings::GetInstance().GetSettingLevel()' in usable,
     'a setting is offered where it can be changed and the chosen level shows it')
to = body(ACTIONS, 'void CHadesPanelActions::ChangeSetting(')
enter = body(ACTIONS, 'bool EnterPeak(')
need('SETTING_VIDEOSCREEN_HADESDVLLMANUAL)' in body(ACTIONS, 'bool Change(') and '!peak->CheckValidity(value)' in enter and
     'return peak->SetValue(value) && manual.SetValue(true);' in enter,
     'the peak of a display that gives none is asked for as a number, and only a good one is used')
need('ChangeSetting(home->GetProperty("hades.fix.setting").asString());' in remedy and
     0 < to.find('Usable(') < to.find('CheckSettingLevelLock(setting->GetLevel(), true)') < to.find('Change(setting)'),
     'and changed under the lock of the settings')
change = body(ACTIONS, 'bool Change(')
need('CGUIDialogYesNo::ShowAndGetInput(' in change and 'toggle->SetValue(!on)' in change and
     'chosen >= 0 && chosen != current && number->SetValue(options[chosen].value)' in change,
     'by an answer in a dialog, never by itself')
need('Text(setting->GetLabel())' not in code(ACTIONS).replace('SettingText(', '') and
     code(ACTIONS).count('SettingText(setting->GetLabel())') >= 3 and 'SettingText(option.label)' in code(ACTIONS) and
     'return SettingText(labelId);' in body(read('xbmc/settings/dialogs/GUIDialogSettingsBase.cpp'),
                                            'std::string CGUIDialogSettingsBase::GetLocalizedString('),
     'its words are those of the settings, in the language of the interface')
report = code(read('xbmc/utils/PlaybackReport.h'))
asked = re.findall(r'"(?:[^":]*:)?((?:hades\.)?[a-z][\w.]*)"', report[report.index('line("LibreELEC Hades"'):])
need(len(asked) > 25 and not [k for k in asked if re.search(r'title|file|path$|host|ip$|user|url|name|serial|mac', k)
                              and k != 'hades.audio.path' and k != 'hades.dv.path'],
     'the report asks for %d values, none a name, a place or a person' % len(asked))
share = body(ACTIONS, 'void FocusShare()')
need('takes(SHARE_BUTTON)' in share and 'shown ? SHARE_BUTTON : PLAYBACK_PAGE' in share and
     '->CanFocus()' in share and 'g_focusTries = 4; FocusShare();' in body(ACTIONS, 'void Write()') and
     'FocusShare();' in body(ACTIONS, 'void CHadesPanelActions::Published()') and
     'g_focusTries = 0;' in body(ACTIONS, 'void CHadesPanelActions::Closed()'),
     'from a key too the button that shows its code gets the focus, once it is there')
number = code(read('xbmc/guilib/guiinfo/GUIControlsGUIInfo.cpp'))
number = number[number.index('bool CGUIControlsGUIInfo::GetInt('):number.index('bool CGUIControlsGUIInfo::GetBool(')]
need('case WINDOW_PROPERTY:' in number and
     'if (text.empty() || read.ec != std::errc() || read.ptr != end) break;' in number,
     'a property is a number, for the two bars, only where all of it is one')
private = body(ACTIONS, 'std::string Report(')
need(not re.search(r'GetPath|GetDynPath|GetVideoInfoTag|m_strTitle|GetHostName|GetCurrentProfile|FriendlyName', private),
     'nor does what gives them')
need('CHadesPanelActions::Closed();' in OWN and 'CHadesPanelActions::Closed();' in
     read('xbmc/dialogs/GUIDialogHadesPlayerInfo.cpp') and
     'CFile::Delete(g_shareImage)' in body(ACTIONS, 'void CHadesPanelActions::Closed()'),
     'its code goes with the page, in both windows')
builtins = code(read('xbmc/interfaces/builtins/PlayerBuiltins.cpp'))
for name, what in (('hadesremedy', 'Remedy'), ('hadesminiline', 'MiniLine'), ('hadesshareplayback', 'Share')):
    need('paramlow == "%s") CHadesPanelActions::%s();' % (name, what) in builtins, 'PlayerControl(%s)' % name)

# ---- the line over the video
present = body(GBM, 'void CWinSystemGbmGLESContext::PresentRender(bool rendered, bool videoLayer)')
need(re.search(r'if \(CGUIDialogHadesMiniInfo::Shown\(\)\) \{ if \(m_dvGuiDrawn > 0 \|\| m_dvStepLevel > m_dvStepBase\) '
               r'CGUIDialogHadesMiniInfo::GiveWay\(\); else MiniInfoArea\(\); \}', present) is not None,
     'the line gives way where the picture under it is drawn simpler, and follows its area')
need('CGUIDialogHadesMiniInfo::Corner() != KODI::UTILS::MINI_INFO::Corner::OFF' in
     body(GBM, 'void CWinSystemGbmGLESContext::UpdateMiniInfo('), 'nothing is worked out for it while it is off')
need('dvbridge_l5_offsets_area(' in body(GBM, 'void CWinSystemGbmGLESContext::MiniInfoArea()') and
     'GetRects(' in body(GBM, 'void CWinSystemGbmGLESContext::MiniInfoArea()'),
     'its area is that of the picture on the screen, and in it the active area of the metadata')
need('Shows()' in LINE and 'GiveWay()' in LINE, 'the window asks the rules of the line')

# ---- the settings
root = ET.parse(os.path.join(K, 'system/settings/settings.xml')).getroot()
by = {s.get('id'): s for s in root.iter('setting')}
first, line = by.get('videoscreen.hadesplayerinfofirst'), by.get('videoscreen.hadesminiline')
need(first is not None and first.findtext('default') == 'false' and line is not None and line.findtext('default') == '0' and
     [o.text for o in line.iter('option')] == ['0', '1', '2', '3', '4'], 'the two settings are there, off')
reset = code(read('xbmc/settings/DisplaySettings.cpp'))
reset = reset[reset.index('HADES_RESET[] = {'):]
reset = reset[:reset.index('};')]
need('"videoscreen.hadesplayerinfofirst"' in reset and '"videoscreen.hadesminiline"' in reset, 'and go back with the rest')
opens = body(OWN, 'void CGUIDialogPlayerProcessInfo::Open_Internal(')
need(re.search(r'if \(!m_afterHades && settings && settings->GetBool\(CSettings::SETTING_VIDEOSCREEN_HADESPLAYERINFOFIRST\) '
               r'&& player && player->IsPlayingVideo\(\) && Initialize\(\) && !m_showsHades\)', opens) is not None and
     'hades && hades->Initialize()' in opens and
     opens.rstrip().endswith('CGUIDialog::Open_Internal(bProcessRenderLoop, param, abandoned);'),
     'the pages of Hades open first where that is asked and they load, else the window of the skin')

# ---- the words, in every language
known = set(re.findall(r'(?m)^msgctxt "#(\d+)"', read('addons/resource.language.en_gb/resources/strings.po')))
english = dict(re.findall(r'(?m)^msgctxt "#(661\d\d)"\nmsgid "(.*)"$',
                          read('addons/resource.language.en_gb/resources/strings.po')))
used = set()
for text in [WATCH, ACTIONS, GBM, read('system/settings/settings.xml'), read('xbmc/settings/HadesEars.cpp'),
             read('xbmc/dialogs/GUIDialogHadesEars.cpp')] + [
        open(f, encoding='utf-8').read() for f in
        glob.glob(os.path.join(K, 'addons/skin.estuary/xml/*.xml')) + glob.glob(os.path.join(K, 'system/hades/*.xml')) +
        glob.glob(os.path.join(K, 'system/hades/overlays/*.xml'))]:
    used |= set(re.findall(r'\b(661\d\d)\b', text))
# (the PC that turns off by itself has some of them, over what plays and in the power menu; the sample rates of an output others)
used |= set(re.findall(r'\b(661\d\d)\b', read('xbmc/powermanagement/SleepTimer.cpp') + read('xbmc/dialogs/GUIDialogHadesFilm.cpp') +
                       read('xbmc/settings/HadesRates.cpp')))
need(used == set(english) and len(used) > 50, '%d texts, each one used%s' % (
    len(english), ''.join(' ' + n for n in sorted(used ^ set(english)))))
bad = []
overlays = sorted(glob.glob(os.path.join(K, 'system/language-overlay/*/strings.po')))
for f in overlays:
    said = dict(re.findall(r'(?m)^msgctxt "#(661\d\d)"\nmsgid ".*"\nmsgstr "(.+)"$', open(f, encoding='utf-8').read()))
    if os.path.basename(os.path.dirname(f)) == 'resource.language.en_us':  # (what is not written otherwise there is read from en_gb)
        said = {**english, **said}
    for n, words in english.items():
        if n not in said or sorted(re.findall(r'\{\d:?\w*\}', words)) != sorted(re.findall(r'\{\d:?\w*\}', said[n])):
            bad.append('%s %s' % (os.path.basename(os.path.dirname(f)), n))
need(len(overlays) > 60 and not bad, 'in %d languages, with the same places for the numbers%s' % (
    len(overlays), ': ' + ', '.join(bad[:6]) if bad else ''))

print('PLAYPAGE-SRC ' + ('PASSED' if not fails else 'FAILED (%d)' % len(fails)))
sys.exit(1 if fails else 0)
