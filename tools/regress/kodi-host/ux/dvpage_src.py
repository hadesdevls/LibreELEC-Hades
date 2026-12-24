# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# dvpage_src.py <Kodi tree>: in the source (the dialog needs Kodi's GUI), the key of its own that opens the player
# information on its Dolby Vision page (1.3, point 66): ActivateWindow(playerprocessinfo,dolbyvision) bound to holding
# Y on a game controller and to Shift+O on a keyboard while a video plays, without taking a key that had an action
# (Y alone stays FullScreen, O stays PlayerProcessInfo); the dialog takes that parameter into hades.info.open before
# the skin's onload runs (Kodi's ActivateWindow opens a dialog with its first parameter, CGUIDialog::Open()), and
# Estuary's dialog opens on the Dolby Vision page (5555) if visible or the overview (5556) otherwise, and forgets it
# when it closes. Prints FAIL lines and DVPAGE-SRC PASSED or FAILED (n) last.
import os
import re
import sys
import xml.dom.minidom

K = sys.argv[1]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(rel):
    return open(os.path.join(K, rel), encoding='utf-8').read()


def fullscreen(rel, device):
    doc = xml.dom.minidom.parseString(read(rel))
    for w in doc.getElementsByTagName('FullscreenVideo'):
        for d in w.getElementsByTagName(device):
            return d
    return None


ACT = 'ActivateWindow(playerprocessinfo,dolbyvision)'
j = fullscreen('system/keymaps/joystick.xml', 'joystick')
ys = [e for e in (j.getElementsByTagName('y') if j else [])]
need(any(e.getAttribute('holdtime') and e.firstChild and e.firstChild.data.strip() == ACT for e in ys),
     'holding Y on a game controller opens the Dolby Vision page')
need(any(not e.getAttribute('holdtime') and e.firstChild and e.firstChild.data.strip() == 'FullScreen' for e in ys),
     'a short press of Y is FullScreen, as before')
k = fullscreen('system/keymaps/keyboard.xml', 'keyboard')
os_ = [e for e in (k.getElementsByTagName('o') if k else [])]
need(any(e.getAttribute('mod') == 'shift' and e.firstChild.data.strip() == ACT for e in os_),
     'Shift+O on a keyboard opens the Dolby Vision page')
need(any(not e.getAttribute('mod') and e.firstChild.data.strip() == 'PlayerProcessInfo' for e in os_),
     'O alone is PlayerProcessInfo, as before')
d = read('xbmc/dialogs/GUIDialogPlayerProcessInfo.cpp')
i = d.find('if (message.GetMessage() == GUI_MSG_WINDOW_INIT)')
end = d.find('return CGUIDialog::OnMessage(message);', i) if i >= 0 else -1
blk = d[i:end] if i >= 0 and end > i else ''
need('"hades.info.open"' in blk and 'GetStringParam(0)' in blk and '"dolbyvision"' in blk,
     'the dialog takes the parameter dolbyvision into hades.info.open when it opens, before the base class runs the '
     'onload of the skin')
x = read('addons/skin.estuary/xml/DialogPlayerProcessInfo.xml')
loads = xml.dom.minidom.parseString(x).documentElement.getElementsByTagName('onload')
actions = [(entry.getAttribute('condition'), entry.firstChild.data if entry.firstChild else '') for entry in loads]
requested = 'String.IsEqual(Window(Home).Property(hades.info.open),dolbyvision)'
playback = 'String.IsEqual(Window(Home).Property(hades.info.open),playback)'
need(actions == [
    ('Player.HasVideo + [!Control.IsVisible(5555) | !' + requested + '] + !' + playback, 'SetFocus(5556)'),
    ('Player.HasVideo + Control.IsVisible(5555) + ' + requested, 'SetFocus(5555)'),
    ('Player.HasVideo + ' + playback, 'SetFocus(5554)'),
], 'a video opens on the overview unless the Dolby Vision shortcut requests a visible tab, or the text of the playback '
   'its page')
need('<onunload>ClearProperty(hades.info.open,Home)</onunload>' in x, '... and forgets it when it closes')
print('DVPAGE-SRC ' + ('FAILED (%d)' % len(fails) if fails else 'PASSED'))
sys.exit(1 if fails else 0)
