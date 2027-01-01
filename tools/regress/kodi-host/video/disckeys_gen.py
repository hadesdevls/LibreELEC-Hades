#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The keys of the two menus of a disc, cut out of Kodi, for disckeys_test.cpp; and that the names of their actions are
the same in the keymap, in the skins and in Kodi."""
import re
import sys
from pathlib import Path

tree, out = Path(sys.argv[1]), Path(sys.argv[2])
here = Path(__file__).resolve().parents[4]
root = tree / 'xbmc/cores/VideoPlayer'
text = {n: (root / n).read_text(encoding='utf-8')
        for n in ('VideoPlayer.cpp', 'DVDInputStreams/DVDInputStreamBluray.cpp')}


def cut(name, start, end):
    s = text[name]
    assert s.count(start) == 1, (name, start, s.count(start))
    i = s.index(start)
    return s[i:s.index(end, i + len(start))]


P, B = text
(out / 'disckeys_cut.h').write_text(
    cut(B, 'bool CDVDInputStreamBluray::OnMenu()', 'bool CDVDInputStreamBluray::IsInMenu()') +
    'bool CVideoPlayer::OnAction(const CAction& action)\n{\n  CDVDInputStreamBluray* const pMenus = &disc;\n'
    '  switch (action.GetID())\n  {\n' +
    cut(P, '    case ACTION_SHOW_VIDEOMENU:   // start button\n', '    if (pMenus->IsInMenu())') + '  return false;\n}\n',
    encoding='utf-8')
assert 'SetDiscTopMenu(pMenu->HasTopMenuBesides());' in cut(P, 'void CVideoPlayer::UpdatePlayState(', '\n}\n')

names = (tree / 'xbmc/input/actions/ActionTranslator.cpp').read_text(encoding='utf-8')
for name, action in (('disctopmenu', 'ACTION_DISC_TOP_MENU'), ('discpopupmenu', 'ACTION_DISC_POPUP_MENU')):
    assert '{"%s", %s},' % (name, action) in names, name
keymap = (tree / 'system/keymaps/remote.xml').read_text(encoding='utf-8')
for window in ('FullscreenVideo', 'VideoMenu'):
    keys = re.search('<%s>(.*?)</%s>' % (window, window), keymap, re.S)[1]
    assert dict(re.findall(r'<(topmenu|dvdmenu)>(\w+)</', keys)) == {'topmenu': 'DiscTopMenu', 'dvdmenu': 'DiscPopupMenu'}, window
for osd in (tree / 'addons/skin.estuary/xml/VideoOSD.xml',
            here / 'packages/mediacenter/kodi-theme-Hades/overlay/xml/VideoOSD.xml'):
    button = re.search(r'<control type="radiobutton" id="70061">(.*?)</control>', osd.read_text(encoding='utf-8'), re.S)[1]
    assert '<onclick>Action(DiscTopMenu)</onclick>' in button, osd
    assert '<visible>Player.Process(disctopmenu)</visible>' in button, osd
assert '{"disctopmenu",         PLAYER_PROCESS_DISC_TOP_MENU},' in (tree / 'xbmc/GUIInfoManager.cpp').read_text(encoding='utf-8')
print('ok')
