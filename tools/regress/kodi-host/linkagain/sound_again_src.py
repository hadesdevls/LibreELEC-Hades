#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""sound_again_src.py <kodi tree>: the ways to start the sound again (IAE::StartAgain()), in the sources: the action
restartsound and the key that has it as Kodi comes, the button of the audio settings of the player with its texts, and
the order of a phone. What they do is run by audio/engine_again.cpp (the output) and viewing/display_resume.py (the film).
One line per check, "ok: <check>" or "FAIL: <check>", then SOUND-AGAIN-SRC PASSED or SOUND-AGAIN-SRC FAILED."""
import os
import re
import sys
from xml.etree import ElementTree as ET

fails = 0


def read(name):
    return open(os.path.join(sys.argv[1], name), encoding='utf-8').read()


def check(name, ok):
    global fails
    fails += not ok
    print('%s: %s' % ('ok' if ok else 'FAIL', name))


names = re.findall(r'^    \{"(\w+)", (ACTION_\w+)\}', read('xbmc/input/actions/ActionTranslator.cpp'), re.M)
check('the action has its name', ('restartsound', 'ACTION_RESTART_SOUND') in names)
ids = re.findall(r'^constexpr const int (\w+) = (\d+);', read('xbmc/input/actions/ActionIDs.h'), re.M)
own = dict(ids).get('ACTION_RESTART_SOUND')
check('... and a number of its own', own and [n for _, n in ids].count(own) == 1)
check('the application does it, whatever window is open', re.search(
    r'if \(action\.GetID\(\) == ACTION_RESTART_SOUND\)\s*\{\s*appPlayer->RestartSound\(\);\s*return true;',
    read('xbmc/application/Application.cpp')))
check('the output is asked first, and then the film waits for it', re.search(
    r'void CApplicationPlayer::RestartSound\(\)\n\{\n  IAE\* ae = CServiceBroker::GetActiveAE\(\);\n  if \(!ae \|\| '
    r'!ae->StartAgain\(\)\)\n    return;\n  if \(const std::shared_ptr<IPlayer> player = GetInternal\(\)\)\n    '
    r'player->WaitForSound\(\);\n\}', read('xbmc/application/ApplicationPlayer.cpp')))
found, taken = [], {}
for window in ET.fromstring(read('system/keymaps/keyboard.xml')):
    for device in window:
        for key in device:
            if isinstance(key.tag, str):
                where = (window.tag.lower(), key.tag, key.get('mod'))
                taken[where] = taken.get(where, 0) + 1
                if (key.text or '').strip().lower() == 'restartsound':
                    found.append(where)
check('a keyboard has it anywhere, on a key that nothing else has', found == [('global', 'u', 'ctrl,shift')] and
      sum(n for (_, tag, mod), n in taken.items() if (tag, mod) == ('u', 'ctrl,shift')) == 1)
dialog = read('xbmc/video/dialogs/GUIDialogAudioSettings.cpp')
check('the audio settings of the player have a button for it', re.search(
    r'settingId == SETTING_AUDIO_HADES_RESTART\)\s*CServiceBroker::GetAppComponents\(\)\.GetComponent<CApplicationPlayer>\(\)'
    r'->RestartSound\(\);', dialog) and
    re.search(r'AddButton\(groupSaveAsDefault, SETTING_AUDIO_HADES_RESTART, 67998, SettingLevel::Basic, "", false, true,\s*'
              r'67999\);', dialog))
english, spanish = (read(name) for name in ('addons/resource.language.en_gb/resources/strings.po',
                                            'system/language-overlay/resource.language.es_es/strings.po'))
for number in (67998, 67999):
    entry = re.search(r'^msgctxt "#%d"\nmsgid "(.+)"\nmsgstr ""$' % number, english, re.M)
    check('... with its text %d, also in Spanish' % number, entry and re.search(
        r'^msgctxt "#%d"\nmsgid "%s"\nmsgstr ".+"$' % (number, re.escape(entry.group(1))), spanish, re.M))
web = read('xbmc/network/hadesweb/WebHeard.cpp')
check('a phone can ask for it, also one that only has the remote control', re.search(
    r'case Op::SOUND_AGAIN:\n      CServiceBroker::GetAppComponents\(\)\.GetComponent<CApplicationPlayer>\(\)->RestartSound\(\);\n', web) and
    'Rule{Op::SOUND_AGAIN, Level::REMOTE, Arg::NONE, Needs::NOTHING}' in read('xbmc/network/hadesweb/Orders.h') and
    'order.op == Op::SOUND_AGAIN)\n    return PARTS::Heard(order, answer);' in read('xbmc/network/hadesweb/HadesWeb.cpp'))
print('SOUND-AGAIN-SRC ' + ('FAILED' if fails else 'PASSED'))
sys.exit(1 if fails else 0)
