#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""display_switch_src.py <kodi tree> <Hades skin>: what is around the code that display_switch_test.cpp runs, in the
sources: the action, the steps for each frame, the message of the player, who else moves the output, and the entry of
the power menu in Estuary and in the Hades skin, with conditions that Kodi has.
One line per check, "ok: <check>" or "FAIL: <check>", then DISPLAY-SWITCH-SRC PASSED or DISPLAY-SWITCH-SRC FAILED."""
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


G = 'xbmc/windowing/gbm/'
check('the action has its name', '{"switchdisplay", ACTION_SWITCH_DISPLAY},' in
      read('xbmc/input/actions/ActionTranslator.cpp'))
ids = re.findall(r'^constexpr const int (\w+) = (\d+);', read('xbmc/input/actions/ActionIDs.h'), re.M)
own = dict(ids).get('ACTION_SWITCH_DISPLAY')
check('... and a number of its own', own and [n for _, n in ids].count(own) == 1)
does = body(read('xbmc/application/Application.cpp'), 'bool CApplication::OnAction(const CAction &action)')
found = re.search(r'if \(action\.GetID\(\) == ACTION_SWITCH_DISPLAY\)\s*\{\s*'
                  r'CServiceBroker::GetWinSystem\(\)->SwitchDisplay\(\);\s*return true;', does)
check('the application does it, whatever window is open', found)
check('... and before the windows, one of which is the power menu that is still closing',
      found and found.start() < does.find('if (CServiceBroker::GetGUI()->GetWindowManager().OnAction(action))'))
gles = read(G + 'WinSystemGbmGLESContext.cpp')
present = body(gles, 'void CWinSystemGbmGLESContext::PresentRender(')
check('its steps go on with each frame', '\n  TickDisplaySwitch();' in present)

player = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
check('the player thread closes the film for it, and goes on only where Kodi does not stop it', re.search(
    r'IsType\(CDVDMsg::PLAYER_LEAVE_DISPLAY\)\)\s*\{\s*WaitForDisplay\(\);\s*if \(m_bAbortRequest\)\s*return;',
    body(player, 'void CVideoPlayer::HandleMessages()')))
check('a file that is opened has left no display', 'm_displayLeave = DisplayLeave::NO;' in
      body(player, 'bool CVideoPlayer::OpenFile('))
forwarded = read('xbmc/application/ApplicationPlayer.cpp')
check('the player in use is the one that is asked', all(
    'player->%s()' % f in body(forwarded, '%s CApplicationPlayer::%s()' % (t, f))
    for t, f in (('bool', 'LeaveDisplay'), ('bool', 'HasLeftDisplay'), ('void', 'TakeDisplay'))))

watch = body(read(G + 'WinSystemGbm.cpp'), 'DRMLiveMove CWinSystemGbm::MoveForDisplayWatch(')
check('nothing else moves Kodi meanwhile',
      0 <= watch.find('m_displaySwitch.Active()') < watch.find('OutputMoveBlockedForMove()'))
steps = read(G + 'WinSystemGbmDisplaySwitch.cpp')
for what, head, how in (
        ('Dolby Vision', 'CDVMenus::State CWinSystemGbmGLESContext::DVMenusState(',
         r's\.busy = [^;]*\|\| DisplaySwitching\(\)[^;]*;'),
        ('HDR10', 'CHdr10Menus::State CWinSystemGbmGLESContext::Hdr10MenusState(',
         r's\.busy = [^;]*DisplaySwitching\(\)[^;]*;'),
        ('BT.2020', 'void CWinSystemGbmGLESContext::SdrMenusTry(', r'DisplaySwitching\(\) \|\| [^{;]*\)\s*return;')):
    check('the menus do not take %s meanwhile' % what, re.search(how, body(gles, head)))
check('the Monitor setting is not written',
      not re.search(r'SETTING_VIDEOSCREEN_MONITOR|SetString|GetSettingsComponent|->Save\(', steps))
check('it is built', 'WinSystemGbmDisplaySwitch.cpp' in read(G + 'CMakeLists.txt'))

info, system = read('xbmc/GUIInfoManager.cpp'), read('xbmc/guilib/guiinfo/SystemGUIInfo.cpp')
label = r'CServiceBroker::GetWinSystem\(\)->SwitchDisplayLabel\(\)'
for name, const, how in (
        ('canswitchdisplay', 'SYSTEM_CAN_SWITCH_DISPLAY', r'value = !%s\.empty\(\);' % label),
        ('switchdisplaylabel', 'SYSTEM_SWITCH_DISPLAY_LABEL', r'value = %s;' % label)):
    check('Kodi has System.' + name, re.search(r'\{"%s",\s+%s\}' % (name, const), info) and
          re.search(r'case %s:\s*\{\s*(//.*\s*)*const CGUIInfoWindowsLock windowsLock;\s*%s\s*return true;' %
                    (const, how), system))

for skin, path in (('Estuary', os.path.join(sys.argv[1], 'addons/skin.estuary')), ('Hades', sys.argv[2])):
    entries = [i for i in ET.parse(os.path.join(path, 'xml/DialogButtonMenu.xml')).iter('item')
               if 'Action(switchdisplay)' in [c.text for c in i.findall('onclick')]]
    check('the power menu of %s has it once, where there is another display' % skin, len(entries) == 1 and
          entries[0].findtext('label') == '$INFO[System.SwitchDisplayLabel]' and
          [c.text for c in entries[0].findall('onclick')] == ['Dialog.Close(shutdownmenu)', 'Action(switchdisplay)'] and
          [c.text for c in entries[0].findall('visible')] == ['System.CanSwitchDisplay'])
print('DISPLAY-SWITCH-SRC FAILED' if fails else 'DISPLAY-SWITCH-SRC PASSED')
sys.exit(1 if fails else 0)
