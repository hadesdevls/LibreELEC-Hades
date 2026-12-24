#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drives the Kodi of the virtual machine as a person does, and says what it finds (home_addons.sh)."""

import json
import os
import re
import socket
import subprocess
import sys
import time

LOGS = '/storage/.kodi/temp'
CATALOG = 'plugin.video.hades.catalog'
OTHER = 'plugin.video.hades.other'
HOME = 'Window(Home).Property(Hades.Home.%s)'
PAGE = 'Window(hadessearch).Property(Hades.Search.%s)'
DIALOG = 'System.HasActiveModalDialog'
ASKS = 'This folder asks what to search. Add it to Hades search instead.'
slowest = 0.0
failed = total = 0


def rpc(method, **params):
    global slowest
    start = time.monotonic()
    while True:
        try:
            link = socket.create_connection(('127.0.0.1', 9090), 20)
            break
        except ConnectionError:  # Kodi is starting
            if time.monotonic() > start + 150:
                raise
            time.sleep(1)
    with link:
        link.sendall(json.dumps({'jsonrpc': '2.0', 'id': 1, 'method': method,
                                 'params': params}).encode())
        data = b''
        while True:
            data += link.recv(65536)
            try:
                answer = json.loads(data)
            except ValueError:
                continue
            if answer.get('id') == 1:
                break
            data = b''
    slowest = max(slowest, time.monotonic() - start)
    return answer.get('result', answer)


def info(*labels):
    values = rpc('XBMC.GetInfoLabels', labels=list(labels))
    return values[labels[0]] if len(labels) == 1 else [values[label] for label in labels]


def true(condition):
    return rpc('XBMC.GetInfoBooleans', booleans=[condition])[condition]


def do(action, wait=0.4):
    subprocess.run(['kodi-send', f'--action={action}'], stdout=subprocess.DEVNULL, check=True)
    time.sleep(wait)


def key(name, wait=0.35):
    rpc(f'Input.{name}')
    time.sleep(wait)


def until(what, seconds=10):
    end = time.monotonic() + seconds
    while time.monotonic() < end:
        if what():
            return True
        time.sleep(0.15)
    return False


def check(label, good, more=''):
    global failed, total
    total += 1
    failed += not good
    print(f'{"ok  " if good else "FAIL"} {label}' + ('' if good else f'  [{more or state()}]'), flush=True)
    if not good:
        shot('fail-' + re.sub(r'\W+', '-', label))


def state():
    labels = ('System.CurrentWindow', 'System.CurrentControl', HOME % 'Label', HOME % 'State',
              'Container.FolderPath', PAGE % '1.State', PAGE % '2.State')
    return ' | '.join(info(*labels)) + f' | {log()[-3:]}'


def shot(name):
    path = f'/storage/shots/{name}.png'
    do(f'TakeScreenshot({path})', 0.2)
    until(lambda: os.path.exists(path) and os.path.getsize(path) > 0, 8)
    time.sleep(0.5)


def log(addon=CATALOG):
    try:
        with open(f'{LOGS}/{addon}.log', encoding='utf-8') as file:
            return file.read().splitlines()
    except FileNotFoundError:
        return []


def pick(label):
    """Choose an entry of the list on screen by its name, with the arrows and OK."""
    window = 'Window.IsActive(selectdialog)'
    if not until(lambda: true(window) and true(DIALOG), 15):
        check(f'a list with {label}', False)
        raise SystemExit
    time.sleep(0.4)
    seen = []
    for _ in range(40):
        now = info('Container(3).ListItem.Label') or info('Container(6).ListItem.Label')
        if now == label:
            key('Select', 0.8)
            return
        seen.append(now)
        key('Down', 0.15)
    check(f'choose {label}', False, seen)
    raise SystemExit


def menu(label):
    """Choose an entry of the context menu of what has the focus."""
    key('ContextMenu', 0.8)
    for _ in range(25):
        if info('System.CurrentControl').strip('[] ') == label:
            key('Select', 1)
            return True
        key('Down', 0.15)
    key('Back')
    return False


def focus(label):
    """Go to an entry of the folder on screen."""
    for _ in range(40):
        if info('ListItem.Label') == label:
            return True
        key('Down', 0.15)
    return False


def write(words):
    if not until(lambda: true('Window.IsActive(virtualkeyboard)'), 15):
        return False
    time.sleep(0.4)
    rpc('Input.SendText', text=words, done=True)
    time.sleep(0.8)
    return True


def ask():
    """The search, as from its button on Home: the keyboard, or, where something was searched before, the page with
    those words, whose field is where one arrives and opens the keyboard."""
    do('Skin.HadesHome(search)', 0.5)
    until(lambda: true('Window.IsActive(virtualkeyboard)') or true('Window.IsActive(hadessearch)'), 10)
    if not true('Window.IsActive(virtualkeyboard)'):
        until(lambda: true('Control.HasFocus(28200)'), 4)
        key('Select', 0.8)


def add(*path, kind='Row of titles', addon='Test Catalogue'):
    do('Skin.HadesHome(edit)', 0.8)
    pick('Add')
    pick('Show a folder of an add-on on Home' if kind else 'Use an add-on in Hades search')
    pick(addon)
    for step in path:
        pick(step)
    if kind:
        pick(kind)


def place(label, notice=False):
    """Put a folder on Home from its menu, in the add-on, without going into it. Kodi lists it once
    for that, and adds one that does not answer in 30 s all the same."""
    good = focus(label) and menu('Show on Home')
    if good:
        pick('Row of titles')
    if good and notice:
        good = until(lambda: true('Window.IsActive(okdialog)'), 10)
        key('Select', 1)
    time.sleep(1)  # (Kodi shows that it waits after 0.2 s)
    check(f'the menu of {label}', good and until(lambda: not true(DIALOG), 40) and
          info('Container.FolderPath') == f'plugin://{CATALOG}/')


def home():
    for _ in range(3):
        if not until(lambda: true(f'Window.IsActive(home) + !{DIALOG}'), 1):
            do('Dialog.Close(all,true)')
            do('ActivateWindow(home)', 1)
    do('Skin.HadesHome(clear)', 0.6)


def show(name, turns=12):
    """Go down Home until the folder with this name."""
    for _ in range(turns):
        do('Skin.HadesHome(next)', 0.3)
        if info(HOME % 'Label').endswith(name):
            return True
    return False


def reaches(state, seconds):
    return until(lambda: info(HOME % 'State') == state, seconds)


def setup():
    for addon in (CATALOG, OTHER, 'skin.hades'):
        rpc('Addons.SetAddonEnabled', addonid=addon, enabled=True)
    with open(f'{LOGS}/kodi.log', encoding='utf-8', errors='replace') as file:
        skins = re.findall(r'load skin from: \S*/(skin\.\w+)/', file.read())
    check('the skin', skins[-1:] == ['skin.hades'] and rpc(
        'Settings.GetSettingValue', setting='lookandfeel.skin').get('value') == 'skin.hades', skins)
    check('the add-ons', all(true(f'System.AddonIsEnabled({addon})') for addon in (CATALOG, OTHER)))


def folders():
    check('nothing is asked before anybody chooses', not log() and not info(HOME % 'Count'))
    add('Films', 'Use this folder')
    check('a folder of the add-on on Home', info(HOME % 'Count') == '1' and
          log()[:2] == ['run root', 'run films'])
    check('its row', show('Films') and reaches('ready', 10) and
          until(lambda: info('Container(28113).NumItems') == '16', 5))
    shot('01-row')
    runs = len(log())
    do('Skin.HadesHome(next)')
    do('Skin.HadesHome(next)', 1)
    check('a recent answer is shown again', info('Container(28113).NumItems') == '16' and
          len(log()) == runs)
    check('labels are plain text', info(HOME % 'Label') == 'Test Catalogue / Films')
    key('Right')
    key('Right')
    key('Right')
    chosen = info('Container(28113).ListItem.Label')
    home()
    show('Films')
    key('Right')
    check('titles are of the add-on', chosen.startswith('Film '), chosen)


def trouble():
    global slowest
    do(f'ActivateWindow(Videos,plugin://{CATALOG}/,return)', 2)
    for label in ('Slow', 'Broken', 'Refused', 'Empty', 'Stuck'):
        place(label)
    label = 'Search with the keyboard'
    if focus(label) and menu('Show on Home'):
        pick('Row of titles')
    check('a folder that asks what to search is no row', until(
        lambda: true('Window.IsActive(selectdialog)') and
        info('Container(3).ListItem.Label') == ASKS, 10) and
        not true('Window.IsActive(virtualkeyboard)') and log()[-1] == "words ''", log()[-3:])
    key('Back', 1)
    home()
    check('and is not on Home', not show(label))
    home()
    slowest = 0.0
    check('broken', show('Broken') and reaches('failed', 10) and
          info(HOME % 'Message') == 'The add-on did not answer')
    shot('02-failed')
    runs = len(log())
    do('Skin.HadesHome(retry)', 2)
    check('try again', log()[runs:] == ['run broken'] and reaches('failed', 10))
    check('refused', show('Refused') and reaches('failed', 10))
    check('empty', show('Empty') and reaches('empty', 10) and
          info(HOME % 'Message') == 'There is nothing here now')
    check('slow', show('Slow') and reaches('loading', 2) and reaches('slow', 10))
    shot('03-slow')
    check('slow, but it comes', reaches('ready', 10) and info('Container(28113).NumItems') == '3')
    check('an add-on that never answers', show('Stuck') and reaches('slow', 12))
    check('Home goes on meanwhile', show('Films') and info(HOME % 'State') == 'ready')
    check('its time limit', show('Stuck') and reaches('failed', 65))
    # The last one, so that nothing goes past it.
    do(f'ActivateWindow(Videos,plugin://{CATALOG}/,return)', 2)
    place('Notice', True)
    home()
    do('Skin.HadesHome(previous)', 0.3)
    check('a message of the add-on', info(HOME % 'Label').endswith('Notice') and
          until(lambda: true('Window.IsActive(okdialog)'), 10))
    key('Select', 1)
    check('goes away as always', until(lambda: info(HOME % 'State') == 'ready', 10))
    check('Kodi never stopped', slowest < 1.0, f'{slowest:.2f} s')
    print(f'# the slowest answer of Kodi in all that: {slowest:.2f} s')


def search():
    # One add-on, never searched: it opens there, with the words written.
    home()
    add('Search with a dialog', kind=None)
    check('a search is found by listing it', info(HOME % 'Search') == '1' and
          log()[-1] == "words ''", log()[-4:])
    do('Skin.HadesHome(search)', 0.5)
    check('one keyboard', write('matrix'))
    path = f'plugin://{CATALOG}/?go=dialog'
    check('the add-on got the words', until(lambda: info('Container.FolderPath') == path, 10) and
          log()[-1] == "words 'matrix'" and info('Container.NumItems') == '6')
    check('no second keyboard', not true('Window.IsActive(virtualkeyboard)'))
    shot('04-first-search')
    key('Back', 1.5)
    check('back to Home', true('Window.IsActive(home)'))

    # The next one is a row of the page, that opens first with what was searched before.
    runs = len(log())
    do('Skin.HadesHome(search)', 0.5)
    check('what was searched before', until(lambda: true('Window.IsActive(hadessearch)'), 5) and
          until(lambda: info(PAGE % 'Last.1') == 'matrix', 4) and not info(PAGE % 'Last.2') and
          true('Control.HasFocus(28200)') and not true('Window.IsActive(virtualkeyboard)') and log()[runs:] == [])
    key('Select', 0.8)
    write('dune')
    check('the page', until(lambda: true('Window.IsActive(hadessearch)'), 5) and
          until(lambda: info(PAGE % '1.State') == 'ready', 10) and
          until(lambda: info('Container(28201).NumItems') == '6', 5))
    check('the focus on the results', until(lambda: true('Control.HasFocus(28201)'), 4) and
          info('Container(28201).ListItem.Label') == 'dune 1' and log()[-1] == "words 'dune'")
    shot('05-page')
    key('Back', 1)

    # The other ways to ask: a keyboard, an entry that opens no folder, and another add-on.
    add('Search with the keyboard', kind=None)
    add('Searches', 'New search', kind=None)
    add('Search with a dialog', kind=None, addon='Other Catalogue')
    runs, other = len(log()), len(log(OTHER))
    check('an entry is not run to choose it', 'run new' not in log())
    ask()
    write('alien')
    until(lambda: info(PAGE % '1.State') == 'ready', 10)
    check('first the known one', info(PAGE % 'Count') == '4' and
          [info(PAGE % f'{n}.State') for n in range(1, 5)] == ['ready', 'open', 'open', 'open'] and
          log()[runs:] == ['run dialog', "words 'alien'"] and len(log(OTHER)) == other)
    shot('06-new-add-ons')
    for row, path, runs_of in ((2, f'plugin://{CATALOG}/?go=keyboard', CATALOG),
                               (3, f'plugin://{CATALOG}/?go=results&query=alien&name=Results+for+alien', CATALOG),
                               (4, f'plugin://{OTHER}/?go=dialog', OTHER)):
        do(f'SetFocus({28220 + row})', 0.5)
        key('Select', 1)
        found = until(lambda: info('Container.FolderPath') == path and
                      info('Container.NumItems') in ('6', '7'), 12)
        check(f'the first search of row {row}', found and "words 'alien'" in log(runs_of)[-3:] and
              not true('Window.IsActive(virtualkeyboard)'))
        for _ in range(4):
            if true('Window.IsActive(hadessearch)'):
                break
            key('Back', 1.2)
        check(f'back to the page from row {row}', true('Window.IsActive(hadessearch)') and
              until(lambda: info(PAGE % f'{row}.State') == 'ready', 12))
    check('the entry ran inside its add-on', 'inside True' in log())
    shot('07-all')
    check('and stays there for the next', log().count("words 'alien'") >= 3)
    runs = len(log())
    do('SetFocus(28200)', 0.4)
    key('Select', 0.8)
    write('up & away')
    ready = until(lambda: [info(PAGE % f'{n}.State') for n in range(1, 4)] == ['ready'] * 3, 25)
    do('SetFocus(28202)', 1)
    ready = ready and until(lambda: info(PAGE % '4.State') == 'ready', 12)
    check('other words for every add-on', ready and info('Container(28203).ListItem.Label') ==
          'up & away 1' and log()[runs:].count("words 'up & away'") == 2 and
          log(OTHER)[-1] == "words 'up & away'" and 'run new' not in log()[runs:])
    shot('08-other-words')
    home()

    # One of the words of before, by itself; then none of them is kept.
    runs = len(log())
    do('Skin.HadesHome(search)', 0.5)
    check('the last ones first', until(lambda: [info(PAGE % f'Last.{n}') for n in range(1, 6)] ==
                                       ['up & away', 'alien', 'dune', 'matrix', ''], 5))
    shot('10-searched-before')
    do('SetFocus(28263)', 0.4)
    key('Select', 0.8)
    check('one of them is searched again', until(lambda: info(PAGE % '1.State') == 'ready', 12) and
          info('Container(28201).ListItem.Label') == 'dune 1' and "words 'dune'" in log()[runs:] and
          not true('Window.IsActive(virtualkeyboard)'))
    home()
    do('Skin.HadesHome(search)', 0.5)
    until(lambda: info(PAGE % 'Last.1') == 'dune', 5)
    first = info(PAGE % 'Last.1')
    do('SetFocus(28260)', 0.4)
    key('Select', 1)
    check('and they can be cleared', first == 'dune' and until(lambda: not info(PAGE % 'Last.1'), 4))
    home()

    # What must not get the words
    do('Skin.HadesHome(edit)', 0.8)
    pick('Add')
    pick('Use an add-on in Hades search')
    pick('Test Catalogue')
    pick('Password')
    check('a password is asked on the screen', until(lambda: true('Window.IsActive(virtualkeyboard)'), 10))
    key('Back', 1.5)
    do('Dialog.Close(all,true)', 1)
    home()


def started():
    """After Kodi starts again: no add-on runs until its folder is on screen."""
    until(lambda: info(HOME % 'Count'), 60)
    time.sleep(12)
    check('no add-on starts with Kodi', not log() and not log(OTHER) and
          int(info(HOME % 'Count') or 0) == 12, log() + [info(HOME % 'Count')])
    check('it starts when its folder is shown', show('Films') and reaches('ready', 15) and
          log() == ['run films'])
    rpc('Addons.SetAddonEnabled', addonid=CATALOG, enabled=False)
    check('an add-on that goes', until(lambda: not info(HOME % 'Label'), 5) and
          true('Window.IsActive(home)'))
    check('its place is kept', show('Not available', 1) and not info(HOME % 'State'))
    shot('09-gone')
    rpc('Addons.SetAddonEnabled', addonid=CATALOG, enabled=True)
    time.sleep(1)
    home()
    check('and it comes back', show('Films') and reaches('ready', 15))
    places = info(HOME % 'Count')  # (Home empties it on the way out)
    do(f'ActivateWindow(Videos,plugin://{CATALOG}/,return)', 2)
    check('off Home from its menu', focus('Films') and menu('Remove from Home'))
    home()
    check('gone from Home', int(info(HOME % 'Count')) == int(places) - 1)


def hostile():
    do(f'ActivateWindow(Videos,plugin://{CATALOG}/,return)', 2)
    place('Hostile')
    home()
    check('addresses are only addresses', show('Hostile') and reaches('ready', 10))
    key('Right')
    key('Select')
    check('it is a title that does not play', until(lambda: true('Window.IsActive(okdialog)'), 10))
    key('Select', 1)
    check('nothing of the add-on is run by the skin', not info('Skin.String(hostile)'))
    home()


if __name__ == '__main__':
    try:
        for part in sys.argv[1:]:
            print(f'## {part}', flush=True)
            globals()[part]()
    except SystemExit:
        pass
    print(f'HOME-ADDONS {" ".join(sys.argv[1:])}: {total - failed}/{total}', flush=True)
