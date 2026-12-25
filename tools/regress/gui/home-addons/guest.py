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
SHELVES = 'plugin.video.hades.shelves'
HOME = 'Window(Home).Property(Hades.Home.%s)'
PAGE = 'Window(hadessearch).Property(Hades.Search.%s)'
ROWS = 'Window(hadesrows).Property(Hades.Rows.%s)'
LINE = 'Container(28300).ListItem.%s'
DIALOG = 'System.HasActiveModalDialog'
FIRST = 'Home · Row of titles'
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


def rows_page(how='add'):
    """The page where the rows of Home are chosen, as from the settings of the skin."""
    do(f'Skin.HadesHome({how})', 0.8)
    if not until(lambda: true('Window.IsActive(hadesrows)') and info(ROWS % 'Page'), 8):
        check('the page of the rows', False)
        raise SystemExit


def line(label):
    """Go to a line of that page."""
    for _ in range(45):
        if info(LINE % 'Label') == label:
            return True
        key('Down', 0.15)
    return False


def press(*labels):
    """Press lines of that page, one after the other, and wait for what the add-on says of each."""
    good = True
    for label in labels:
        good = line(label) and good
        key('Select', 0.4)
        good = until(lambda: info(ROWS % 'Waits') == '' and info(LINE % 'Property(State)') != 'waits', 20) and good
    return good


def save():
    do('SetFocus(28301)', 0.3)
    key('Select', 0.8)


def add(*path, kind=FIRST, addon='Test Catalogue'):
    """A folder of an add-on on Home, or for the search, with the page of the rows."""
    rows_page()
    if not press(addon, *path):
        check(f'the lines {path}', False)
    if kind is None:
        key('Select')  # (one that asks what to search is not ticked before the user knows it)
    save()
    if kind:
        pick(kind)
    until(lambda: info(ROWS % 'Page') == 'rows', 5)
    key('Back', 1)


def add_search(*path, addon='Test Catalogue'):
    """The walk through an add-on to the entry that asks: some of them open no folder."""
    rows_page('edit')
    do('SetFocus(28302)', 0.3)
    key('Select', 0.8)
    pick(addon)
    for step in path:
        pick(step)
    # (the keyboard of an add-on that asks for something stays as it is, for who called)
    if until(lambda: info(ROWS % 'Page') == 'rows' and not true(DIALOG), 5):
        key('Back', 1)


def place(label, where=FIRST):
    """Put a folder on Home from its menu, in the add-on, without going into it. Kodi lists it for that,
    and after 10 s it asks for the place all the same."""
    folder = info('Container.FolderPath')
    good = focus(label) and menu('Show on Home')
    if good:
        good = until(lambda: true('Window.IsActive(selectdialog)'), 20)
        pick(where)
    time.sleep(1)
    check(f'the menu of {label}', good and until(lambda: not true(DIALOG), 10) and
          info('Container.FolderPath') == folder)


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
    for addon in (CATALOG, OTHER, SHELVES, 'skin.hades'):
        rpc('Addons.SetAddonEnabled', addonid=addon, enabled=True)
    with open(f'{LOGS}/kodi.log', encoding='utf-8', errors='replace') as file:
        skins = re.findall(r'load skin from: \S*/(skin\.\w+)/', file.read())
    check('the skin', skins[-1:] == ['skin.hades'] and rpc(
        'Settings.GetSettingValue', setting='lookandfeel.skin').get('value') == 'skin.hades', skins)
    check('the add-ons', all(true(f'System.AddonIsEnabled({addon})') for addon in (CATALOG, OTHER, SHELVES)))


def folders():
    check('nothing is asked before anybody chooses', not log() and not info(HOME % 'Count'))
    add('Films')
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
    check('a folder that asks what to search is no row', focus(label) and menu('Show on Home') and until(
        lambda: true('Window.IsActive(selectdialog)') and info('Container(3).NumItems') == '2' and
        info('Container(3).ListItem.Label') == 'Use in Hades search', 10) and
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
    place('Notice')
    home()
    do('Skin.HadesHome(previous)', 0.3)
    check('a message of the add-on does not open over Home', info(HOME % 'Label').endswith('Notice') and
          reaches('ready', 10) and not true(DIALOG) and info('Container(28113).NumItems') == '2')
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
    add_search('Searches', 'New search')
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
    add_search('Password')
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

    # Its rows have what they had, although their add-on fails now.
    check('no row asks its add-on either', not log(SHELVES), log(SHELVES))
    section(1)
    check('the rows are there at once', row(1, 'State') == 'ready' and count(1) == '21' and count(3) == '18')
    check('and stay', until(lambda: 'run films trending' in log(SHELVES), 8) and time.sleep(2) is None and
          row(1, 'State') == 'ready' and count(1) == '21')
    shot('16-from-the-copy')


def mode(name):
    with open(f'{LOGS}/shelves.mode', 'w', encoding='utf-8') as file:
        file.write(name)


def section(number):
    """Home, on an entry of its main menu."""
    home()
    do(f'SetFocus(9000,{number},absolute)', 1)


def row(slot, what, of='movies'):
    return info(HOME % f'{of}.{slot}.{what}')


def count(slot):
    return info(f'Container({31000 + slot * 10 + {"poster": 1, "landscape": 2, "tiles": 3}[row(slot, "Look")]}).NumItems')


def rows():
    """The lists of an add-on inside the sections of Home."""
    global slowest
    slowest = 0.0
    mode('')
    home()
    check('Home as it is without them', not info(HOME % 'movies.Count') and not log(SHELVES))
    rows_page()
    check('an add-on is asked only for what is pressed', press('Night Cinema') and log(SHELVES) == ['run root'])
    check('its lists', press('Movies', 'Trending', 'Recently added') and info(LINE % 'Property(Mark)') == 'on' and
          info(LINE % 'Label2') == 'Movies' and log(SHELVES) ==
          ['run root', 'run movies', 'run films trending', 'run films recent'], log(SHELVES))
    check('genres', press('Genres') and info(LINE % 'Label') == 'Genres' and info(LINE % 'Property(Open)') == 'yes')
    key('Down')
    key('Select', 0.6)
    check('as tiles', info(LINE % 'Label') == 'All of these, as tiles' and info(LINE % 'Property(Mark)') == 'on')
    check('one that wants to sign in opens nothing', press('Only for members') and not true(DIALOG) and
          info(LINE % 'Label2') == 'The add-on has a question' and true('Window.IsActive(hadesrows)') and
          log(SHELVES)[-1] == 'members end', log(SHELVES)[-6:])
    shot('11-choose')
    save()
    pick('Each one in its section: Movies, TV shows or Videos')
    check('all of them in one go', until(lambda: info(ROWS % 'Page') == 'rows', 5) and
          all([line(label) and info(LINE % 'Label2') == 'Night Cinema' for label in ('Trending', 'Recently added', 'Genres')]))
    shot('12-chosen')
    key('Back', 1)

    section(1)
    check('in the section of the films', until(lambda: [row(n, 'State') for n in (1, 2, 3)] == ['ready'] * 3, 15) and
          [row(n, 'Label') for n in (1, 2, 3)] == ['Trending', 'Recently added', 'Genres'] and
          row(1, 'AddOn') == 'Night Cinema')
    check('twenty titles, and the rest behind the last', [count(n) for n in (1, 2, 3)] == ['21', '21', '18'] and
          info('Container(31011).ListItemAbsolute(20).Label') == 'See all' and
          'Next page (2)' not in [info(f'Container(31011).ListItemAbsolute({n}).Label') for n in (0, 19)])
    key('Down')
    key('Right')
    key('Right')
    check('with the keys of a remote', true('Control.HasFocus(31011)') and
          info('Container(31011).ListItem.Label') == 'Paper Lanterns')
    shot('13-movies')
    runs = len(log(SHELVES))
    key('Select', 1)
    check('it plays', until(lambda: true('Player.HasVideo'), 15) and 'run play 2' in log(SHELVES)[runs:])
    until(lambda: float(rpc('Player.GetProperties', playerid=1, properties=['percentage']).get('percentage', 0)) > 3, 15)
    runs = len(log(SHELVES))
    do('ActivateWindow(home)', 4)
    check('nothing is asked while it plays', len(log(SHELVES)) == runs, log(SHELVES)[runs:])
    do('PlayerControl(Stop)', 1)
    check('back on the same title', until(lambda: true('Window.IsActive(home) + Control.HasFocus(31011)'), 8) and
          info('Container(31011).ListItem.Label') == 'Paper Lanterns')
    check('and its marks are asked for again', until(lambda: 'run films trending' in log(SHELVES)[runs:], 8))
    key('Down')
    key('Down')
    key('Right')
    genre = info('Container(31033).ListItem.Label')
    key('Select', 2)
    check('a genre opens its films, in the column where one was', genre == 'Comedy' and until(
        lambda: info('Container.FolderPath') == f'plugin://{SHELVES}/?go=films&list={genre}', 10))
    key('Back', 1.5)
    check('and back to it', until(lambda: true('Window.IsActive(home) + Control.HasFocus(31033)'), 5) and
          info('Container(31033).ListItem.Label') == genre)

    # One that fails, from the menu of its folder
    do(f'ActivateWindow(Videos,plugin://{SHELVES}/,return)', 2)
    place('Broken list', 'Movies')
    section(1)
    do('SetFocus(31033)', 0.5)
    check('it says so, with a way to try again', until(lambda: row(4, 'State') == 'failed', 15) and
          row(4, 'Message') == 'This row could not be loaded' and row(4, 'Action') == 'Try again')
    key('Down', 0.6)
    shot('14-failed')
    runs = len(log(SHELVES))
    good = true('Control.HasFocus(31044)')
    key('Select', 1)
    check('and it does', good and until(lambda: log(SHELVES)[runs:] == ['run broken'], 5) and
          until(lambda: row(4, 'State') == 'failed', 8))
    do(f'ActivateWindow(Videos,plugin://{SHELVES}/,return)', 2)
    check('off Home from the same menu', focus('Broken list') and menu('Remove from Home'))
    section(1)
    check('and gone', info(HOME % 'movies.Count') == '3' and not row(4, 'State'))

    rpc('Addons.SetAddonEnabled', addonid=SHELVES, enabled=False)
    check('an add-on that goes takes its rows', until(lambda: not info(HOME % 'movies.Count'), 5) and
          true('Window.IsActive(home)'))
    shot('15-without')
    rpc('Addons.SetAddonEnabled', addonid=SHELVES, enabled=True)
    check('and they come back with it', until(lambda: [row(n, 'State') for n in (1, 2, 3)] == ['ready'] * 3, 20))
    check('Kodi never stopped with the rows', slowest < 1.0, f'{slowest:.2f} s')
    print(f'# the slowest answer of Kodi with the rows: {slowest:.2f} s')
    home()
    mode('fail')


def film():
    """(3.0.1) The button of the film goes with it: the one that takes the focus then is the menu."""
    home()
    rpc('Player.Open', item={'file': '/storage/.kodi/addons/plugin.video.hades.shelves/clip.avi'})
    until(lambda: true('Player.HasVideo'), 10)
    rpc('Player.SetRepeat', playerid=1, repeat='one')
    do('ActivateWindow(home)', 1)
    do('SetFocus(803)', 0.5)
    check('the button of the film', true('Control.HasFocus(803)'))
    key('Select', 1)
    check('goes back to it', true('Window.IsActive(fullscreenvideo)'))
    do('PlayerControl(Stop)', 1.5)
    check('after the film, the menu has the focus', until(lambda: true('Window.IsActive(home) + Control.HasFocus(9000)'), 5),
          info('System.CurrentControlID'))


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
