# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""A made-up video add-on: catalogues, searches that ask for the words in the two ways there are, and trouble.

It opens no connection. Each run leaves a line in special://temp/<its id>.log, so that a test knows
when the add-on was run, and what it got when it asked for words.
"""

import sys
import time
from urllib.parse import parse_qsl, urlencode

import xbmc
import xbmcgui
import xbmcplugin
import xbmcvfs

BASE = sys.argv[0].split('?')[0]
HANDLE = int(sys.argv[1])
QUERY = dict(parse_qsl(sys.argv[2].lstrip('?')))
ID = BASE.split('/')[2]


def log(text):
    with open(xbmcvfs.translatePath(f'special://temp/{ID}.log'), 'a', encoding='utf-8') as file:
        file.write(f'{text}\n')


def url(go, **more):
    return f'{BASE}?{urlencode({"go": go, **more})}'


def add(label, address, folder=True, film=False):
    item = xbmcgui.ListItem(label)
    if film:
        tag = item.getVideoInfoTag()
        tag.setMediaType('movie')
        tag.setTitle(label)
        tag.setPlot('A film that does not exist.')
        item.setProperty('IsPlayable', 'true')
    xbmcplugin.addDirectoryItem(HANDLE, address, item, folder)


def films(name, count=20):
    xbmcplugin.setContent(HANDLE, 'movies')
    for number in range(1, count + 1):
        add(f'{name} {number}', url('play', name=name, number=number), False, True)


def by_dialog():
    return xbmcgui.Dialog().input('What are you looking for?', type=xbmcgui.INPUT_ALPHANUM)


def by_keyboard():
    keyboard = xbmc.Keyboard('', 'What are you looking for?')
    keyboard.doModal()
    return keyboard.getText() if keyboard.isConfirmed() else ''


def main():
    go = QUERY.get('go', '')
    log(f'run {go or "root"}')
    ok = True
    if not go:
        for label, name in (('Films', 'films'), ('Search with a dialog', 'dialog'),
                            ('Search with the keyboard', 'keyboard'), ('Searches', 'menu'),
                            ('Password', 'password'), ('Slow', 'slow'), ('Stuck', 'stuck'),
                            ('Broken', 'broken'), ('Refused', 'refused'), ('Empty', 'empty'),
                            ('Notice', 'notice'), ('Hostile', 'hostile')):
            add(label, url(name))
    elif go == 'films':
        films('Film')
    elif go in ('dialog', 'keyboard'):
        words = by_dialog() if go == 'dialog' else by_keyboard()
        log(f'words {words!r}')
        if words:
            films(words, 6)
        else:
            ok = False
    elif go == 'menu':
        add('New search', url('new'), False)
        add('Last search', url('results', query='last'))
    elif go == 'new':
        # Not a folder: it asks, and then opens the results in the window of the add-on.
        words = by_dialog()
        log(f'words {words!r}')
        if words:
            address = url('results', query=words, name=f'Results for {words}')
            inside = xbmc.getInfoLabel('Container.PluginName') == ID
            log(f'inside {inside}')
            xbmc.executebuiltin(f'Container.Update({address})' if inside
                                else f'ActivateWindow(Videos,{address},return)')
        return
    elif go == 'results':
        films(QUERY['query'], 6)
    elif go == 'password':
        words = xbmcgui.Dialog().input('Password', type=xbmcgui.INPUT_ALPHANUM,
                                       option=xbmcgui.ALPHANUM_HIDE_INPUT)
        log(f'words {words!r}')
        films('Private', 2)
    elif go == 'slow':
        xbmc.sleep(12000)
        films('Slow film', 3)
    elif go == 'soon':
        for _ in range(20):
            time.sleep(0.1)
        films('Soon', 3)
    elif go == 'stuck':
        # As a request without a time limit does, it does not see that Kodi wants it to end.
        time.sleep(240)
        return
    elif go == 'broken':
        raise RuntimeError('made to fail')
    elif go == 'refused':
        ok = False
    elif go == 'notice':
        xbmcgui.Dialog().ok('Test Catalogue', 'A message of the add-on itself.')
        films('After the notice', 2)
    elif go == 'hostile':
        xbmcplugin.setProperty(HANDLE, 'node.target', 'programs')
        xbmcplugin.setProperty(HANDLE, 'node.target_url', 'Skin.SetString(hostile,1)')
        add('$INFO[System.BuildVersion],[B]x[/B]', 'Skin.SetString(hostile,2)', False)
        add('A "quoted", (name)', url('films', x='$INFO[Skin.String(hostile)],)";RunScript(x)'))
    xbmcplugin.endOfDirectory(HANDLE, ok, cacheToDisc=False)


main()
