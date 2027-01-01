#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""sound_light_src.py <kodi tree>: what is around the code that sound_light_test.cpp, second_output_test.cpp and
engine_follow.cpp run, in the sources: where the lists of the settings offer an output that is off, that its value is never
stored, who turns it on and when, that nothing of it is left behind, and its texts. One line per check, "ok: <check>" or
"FAIL: <check>", then PASSED or FAILED."""
import os
import re
import sys

fails = 0


def read(name):
    return open(os.path.join(sys.argv[1], name), encoding='utf-8').read()


def check(name, ok):
    global fails
    fails += not ok
    print('%s: %s' % ('ok' if ok else 'FAIL', name))


def body(src, head):
    i = src.find(head)
    if i < 0:
        return ''
    i = src.index('{', i)
    depth = 0
    for j in range(i, len(src)):
        depth += (src[j] == '{') - (src[j] == '}')
        if depth == 0:
            return src[i:j + 1]
    return ''


def order(src, *parts):
    """each of these parts is there, one after the other"""
    at = -1
    for part in parts:
        at = src.find(part, at + 1)
        if at < 0:
            return False
    return True


GBM = 'xbmc/windowing/gbm/'
AE = 'xbmc/cores/AudioEngine/Engines/ActiveAE/'
value = body(read('xbmc/settings/lib/Setting.cpp'), 'bool CSettingString::SetValue(')
check('a value that stands for an output that is off is never stored, not even for a moment',
      order(value, 'if (taker && taker(value))\n    return true;', 'LockForWrite()', 'ApplyValue<CSettingString>('))
settings = read(AE + 'ActiveAESettings.cpp')
check('both device settings are asked for it, while there is an engine to answer',
      order(body(settings, 'CActiveAESettings::CActiveAESettings('), 'for (const bool passthrough : {false, true})',
            'SetValueTaker([passthrough](const std::string& value)') and
      order(body(settings, 'CActiveAESettings::~CActiveAESettings('), 'for (const bool passthrough : {false, true})', 'SetValueTaker({});'))
fill = body(settings, 'void CActiveAESettings::SettingOptionsAudioDevicesFillerGeneral(')
check('the outputs that are off are at the end of both lists, by their names', order(
    fill, 'EntriesFor(', 'CSoundDisplays::Get(), m_instance->m_audioEngine.DisplaysWithSound()', 'Get(66270)',
    'list.emplace_back(label, entry.value);'))
changed = body(settings, 'void CActiveAESettings::OnSettingChanged(')
check('what the user chooses afterwards ends what was asked for, and is his own choice',
      order(changed, 'if (!automatic)', 'CSoundDisplays::Forget(passthrough);', 'UserChoseOutput(passthrough);'))
light = read(GBM + 'WinSystemGbmSoundLight.cpp')
tick = body(light, 'void CWinSystemGbm::TickSoundLight(')
check('a film in native Dolby Vision is not touched', 'facts.film = NativeDVOutputInUse() && player && player->IsPlayingVideo();' in tick)
check('nothing is asked while a change of mode, of display or of the second screen is on its way',
      'facts.busy = secondBusy || !settled || !drm->OtherOutputsSettled();' in tick and
      all(w in re.sub(r'\s+', ' ', tick) for w in ('!drm->ModesetPending()', '!drm->ModesetRetryPending()', '!DisplaySwitchActive()')))
present = body(read(GBM + 'WinSystemGbmGLESContext.cpp'), 'void CWinSystemGbmGLESContext::PresentRender(')
check('... which is looked at after each frame, also in the menus',
      order(present, 'TickSecondScreen();', 'TickSoundLight(m_second && m_second->ComesOn());'))
check('... and the second screen waits for it in turn', '!SoundLightAsks()' in body(
    read(GBM + 'WinSystemGbmSecondScreen.cpp'), 'void CWinSystemGbmGLESContext::TickSecondScreen('))
system = read(GBM + 'WinSystemGbm.cpp')
check('Kodi moves to another display when the driver is done with it',
      order(body(system, 'CWinSystemGbm::OutputMoved CWinSystemGbm::MoveOutputTo('), 'LeaveSecondScreen(', 'LeaveSoundLight();'))
check('it ends before the graphics card is let go', order(body(system, 'bool CWinSystemGbm::DestroyWindowSystem()'), 'EndSoundLight();',
                                                          'm_displayWatch.reset();'))
utils = read(GBM + 'drm/DRMUtils.cpp')
check('an output that was turned on for its sound is not turned off as one that Kodi does not use',
      'm_soundHeld.contains({node, connector})' in body(utils, 'bool CDRMUtils::KeepsOutputOn('))
check('each output is told in the log when what is known of it changes',
      order(body(utils, 'bool CDRMUtils::LookAtSoundOutputs('), 'if (seen == m_soundSeen)', 'return false;', '"Sound outputs: {}"'))
for name in ('addons/resource.language.en_gb/resources/strings.po', 'system/language-overlay/resource.language.es_es/strings.po'):
    texts = dict(re.findall(r'msgctxt "#(662\d\d)"\nmsgid "(.*)"\n', read(name)))
    said = dict(re.findall(r'msgctxt "#(662\d\d)"\nmsgid ".*"\nmsgstr "(.*)"\n', read(name)))
    own = said if 'overlay' in name else texts
    check('its four texts name the display (%s)' % name.split('.')[-2][:5],
          all(own.get(i, '').count('{0}') == 1 and not re.search('[\u2013\u2014\u00b7|]', own[i]) for i in ('66270', '66271', '66272', '66273')))
print('FAILED (%d)' % fails if fails else 'PASSED')
sys.exit(1 if fails else 0)
