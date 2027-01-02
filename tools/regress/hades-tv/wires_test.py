# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# wires_test.py <Kodi tree> <xml folder of the Hades skin>
# Where the control of the television is tied to Kodi, read in its sources: what is off until the user chooses it, when it
# is told that a film or the PC comes and goes, where its window opens from and what makes way for it, and what is never
# written in the log. What it does then is in the other tests (player_test.cpp).
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

KODI, THEME = map(pathlib.Path, sys.argv[1:3])
failed = done = 0


def check(good, what, seen=''):
    global failed, done
    done += 1
    if not good:
        failed += 1
        print('FAIL: %s%s' % (what, ': %s' % (seen,) if seen else ''))


def read(name):
    return (KODI / name).read_text(encoding='utf-8')


def body(text, starts):
    at = text.index(starts)
    return text[at:text.index('\n}\n', at)]


# ---- its settings: none does anything until it is chosen, and none has where it is, its name or its key
settings = {s.get('id'): s for s in ET.fromstring(read('system/settings/settings.xml')).iter('setting')}
own = {n[len('videoscreen.hadestv'):]: s for n, s in settings.items() if n.startswith('videoscreen.hadestv')}
DEFAULTS = {'brand': '', 'modesdr': '', 'modehdr': '', 'modedv': '', 'lightsdr': '-1', 'lighthdr': '-1', 'lightdv': '-1',
            'poweron': 'false', 'poweroff': 'false', 'toinput': 'false', 'input': '0', 'volume': 'false'}
check(set(own) == set(DEFAULTS) | {'', 'controls', 'code'}, 'its settings are those', sorted(own))
for name, default in DEFAULTS.items():
    check((own[name].findtext('default') or '') == default, '%s: as it always was until it is chosen' % name)
for name, s in own.items():
    if name in ('', 'brand'):
        continue
    tied = {c.get('setting') for c in list(s.iter('condition')) + list(s.iter('dependency')) if c.get('setting')}
    check(tied == {'videoscreen.hadestvbrand'}, '%s: only where a television is connected' % (name or 'hadestv'), tied)
check(own['brand'].findtext('visible') == 'false', 'its make is not a row')
display = read('xbmc/settings/DisplaySettings.cpp')
lists = re.findall(r'"videoscreen\.hadestv(\w*)"', display)
twice = [n for n in DEFAULTS if n != 'brand']
check(all(lists.count(n) >= 2 for n in twice), 'Reset Hades puts them all back', [n for n in twice if lists.count(n) < 2])
for words in ('addons/resource.language.en_gb/resources/strings.po',):
    text = read(words)
    check(all('msgctxt "#%d"' % n in text for n in range(67700, 67760)), 'its texts are those of Kodi')

# ---- it is there from the start to the end of Kodi
manager = read('xbmc/ServiceManager.cpp')
check(re.search(r'm_tvControl = std::make_unique<TV::CTvControl>\(\);', body(manager, 'bool CServiceManager::InitStageThree(')), 'it starts with Kodi')
check(re.search(r'm_tvControl\.reset\(\);', body(manager, 'void CServiceManager::DeinitStageThree(')), 'and ends with it, before what it needs')

# ---- films
player = read('xbmc/application/ApplicationPlayer.cpp')
check(re.match(r'[^{]*\{\s*(?://[^\n]*\s*)?TV::FilmEnds\(\);', body(player, 'void CApplicationPlayer::ClosePlayer()')), 'it is told that a film ends before the player goes')
check(re.search(r'\{\s*TV::FilmBegins\(\);', body(player, 'bool CApplicationPlayer::OpenFile(')), 'and that one begins')
gl = read('xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp')
check(re.search(r'if \(const auto display = ShownDisplayInfo\(\)\)\s*TV::FeedDisplay\(display->Edid\(\)\);', gl), 'and which display it is')

# ---- the PC
messages = read('xbmc/application/ApplicationMessageHandling.cpp')
for message, does in (('POWERDOWN', 'EXITCODE_POWERDOWN'), ('HIBERNATE', '.Hibernate()'), ('SUSPEND', '.Suspend()')):
    at = re.search(r'case TMSG_%s:(.*?)\n      break;\n\n' % message, messages, re.S).group(1)
    hold = re.search(r'if \(TV::HoldPower\(TMSG_%s\) \|\| PROJECTOR::HoldPower\(TMSG_%s\)\)\s*break;' % (message, message), at)
    check(hold and hold.end() < at.index(does), '%s: the television is told first' % message.lower())
check(messages.count('TV::HoldPower(') == 3, 'and only then: to restart is not to go')
wake = body(read('xbmc/powermanagement/PowerManager.cpp'), 'void CPowerManager::OnWake(')
check(0 <= wake.find('WaitForNet()') < wake.find('TV::PcWoke();'), 'it is turned on once the network is back')

# ---- its panel, with the picture of Kodi
power = read('xbmc/application/ApplicationPowerHandling.cpp')
off, on = body(power, 'void CApplicationPowerHandling::TurnPictureOff()'), body(power, 'bool CApplicationPowerHandling::WakeUpScreenSaverAndDPMS(')
check(off.count('TV::PictureIsDark(true);') == 1 and on.count('TV::PictureIsDark(false);') == 1 and power.count('TV::PictureIsDark(') == 2, 'its panel goes dark and is lit with the picture')
control = read('xbmc/network/TvControl.cpp')
panel = body(control, 'void CTvControl::Panel(')
check(0 < panel.find('kept.panel = had;') < panel.find('m_link.Put(PANEL, PANEL_OFF, m_tv)'), 'what its panel had is written down before it goes dark')
for where in ('void CTvControl::Process()', 'void CTvControl::TakeUp(', 'void CTvControl::Leaves('):
    check('GivePanel();' in body(control, where), 'its panel is lit as %s ends' % where.split('::')[1])

# ---- the volume
app = read('xbmc/application/Application.cpp')
check('if (action.GetID() != ACTION_VOLUME_SET && TV::VolumeKey(action.GetID() == ACTION_VOLUME_UP ? 1 : -1))\n      return true;' in app and
      'if (TV::MuteKey())\n      return true;' in app, 'its keys go to the television, and to Kodi where it does not take them')

# ---- what was left on the way
control = read('xbmc/network/TvControl.cpp')
begins = body(control, 'CTvControl::CTvControl()')
check(0 < begins.find('m_kept = std::move(*kept);') < begins.find('m_owes = Owes(m_kept);') < begins.find('Create();'),
      'what a film left changed as Kodi went is known from the start, also if nothing is wanted now')

# ---- its window
named = '{"hadestv", WINDOW_DIALOG_HADES_TV}'
windows = read('xbmc/guilib/GUIWindowManager.cpp')
check('Add(new CGUIDialogHadesTv);' in windows and 'DestroyWindow(WINDOW_DIALOG_HADES_TV);' in windows and named in read('xbmc/input/WindowTranslator.cpp') and
      'GUIDialogHadesTv.cpp' in read('xbmc/dialogs/CMakeLists.txt'), 'its window is one of those of Kodi')
for what, sid, group in (('Video', 'SETTING_VIDEO_HADES_TV', 'groupVideoStream'), ('Audio', 'SETTING_AUDIO_HADES_TV', 'groupAudio')):
    menu = read('xbmc/video/dialogs/GUIDialog%sSettings.cpp' % what)
    check('if (TV::IsConnected())\n    AddButton(%s, %s, 67704, SettingLevel::Basic);' % (group, sid) in menu and
          re.search(r'settingId == %s\)\s*\{[^}]*Close\(\);[^}]*WINDOW_DIALOG_HADES_TV, 0\);' % sid, menu),
          'it opens from the %s settings of the player, where there is a television' % what.lower())
for name, place, side in (('Estuary', KODI / 'addons/skin.estuary/xml', 'HadesControlsOverFilm'), ('Hades', THEME, 'HadesPlayerSettings')):
    pages = {f: (place / f).read_text(encoding='utf-8') for f in ('DialogSettings.xml', 'Includes_SettingsDialog.xml', 'VideoOSD.xml', 'MusicOSD.xml')}
    said = dict(re.findall(r'<expression name="(\w+)">([^<]*)</expression>', pages['Includes_SettingsDialog.xml'])).get(side, '')
    check('Window.IsActive(hadestv)' in said.split(' | ') and '$EXP[%s]' % side in pages['DialogSettings.xml'], '%s: at the side of the film' % name)
    check('| Window.IsVisible(hadestv) |' in pages['VideoOSD.xml'] and '+ !Window.IsActive(hadestv) +' in pages['MusicOSD.xml'], '%s: the player controls make way for it' % name)

panel = read('xbmc/dialogs/GUIDialogHadesTv.cpp')
trial = body(panel, 'void CGUIDialogHadesTv::AddTrial(')
check('AddInfoLabelButton(group, KEEP, 67750, SettingLevel::Basic, NOTHING, true, 67753);' in trial and 'AddButton(group, id, label, SettingLevel::Basic, "", false, true, 67753);' in trial and
      'row(\n      FILMS, 67751,' in trial and 'row(\n      BACK, 67752,' in trial, 'what is on trial has its rows in sight')
dialog = read('xbmc/network/TvDialog.cpp')
connect = body(dialog, 'void ShowConnect()')
check('CGUIMessage message(GUI_MSG_UPDATE, WINDOW_SETTINGS_SYSTEM, 0);' in connect and len(re.findall(r'(?:Disconnect\(\);\s*return|ConnectTo\(\*found\);)\s*done\(\);', connect)) == 2,
      'the settings show the rows of the one that was connected, and not those of one that is gone')

# ---- the log
for name in ('network/TvControl.cpp', 'network/TvDialog.cpp', 'network/TvLink.cpp', 'network/TvStore.cpp', 'network/HelperLink.cpp', 'dialogs/GUIDialogHadesTv.cpp', 'network/hadesweb/WebTv.cpp'):
    for line in re.findall(r'CLog::LogF?\((.*?)\);\n', read('xbmc/' + name), re.S):
        secret = re.search(r'(?:\.|->|\b)(address|name|key|pin|code|mac|id)\b(?!\()', re.sub(r'"[^"]*"|\b(?:change\.|ask\.|back->)name\b', '', line))
        check(not secret, 'the log has nothing of whose television it is (%s)' % name, secret and secret.group(0))

print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, done))
sys.exit(1 if failed else 0)
