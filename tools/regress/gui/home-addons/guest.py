#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Drives the Kodi of the virtual machine as a person does, and says what it finds (home_addons.sh)."""

import codecs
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
ASKS = 'script.hades.asks'
HOME = 'Window(Home).Property(Hades.Home.%s)'
PAGE = 'Window(hadessearch).Property(Hades.Search.%s)'
ROWS = 'Window(hadesrows).Property(Hades.Rows.%s)'
LINE = 'Container(28300).ListItem.%s'
DIALOG = 'System.HasActiveModalDialog'
FIRST = 'Home / Row of titles'
slowest = 0.0
failed = total = 0


def reply(link, method):
    """One TCP read can end in the middle of a character or contain several replies."""
    text = codecs.getincrementaldecoder('utf-8')()
    decoder = json.JSONDecoder()
    start = time.monotonic()
    deadline = start + 20
    data = ''
    received = skipped = 0
    try:
        while True:
            left = deadline - time.monotonic()
            if left <= 0:
                raise TimeoutError(method)
            link.settimeout(left)
            chunk = link.recv(65536)
            if not chunk:
                raise EOFError(method)
            received += len(chunk)
            data += text.decode(chunk)
            data = data.lstrip()
            while data:
                try:
                    message, end = decoder.raw_decode(data)
                except json.JSONDecodeError:
                    break
                if not isinstance(message, dict):
                    raise ValueError('Expected a JSON-RPC object')
                data = data[end:].lstrip()
                if message.get('id') == 1:
                    if 'error' in message or 'result' not in message:
                        raise ValueError(f'{method} failed, code {message.get("error", {}).get("code")}')
                    return message['result']
                skipped += 1
    finally:
        if skipped or method == 'Player.SetRepeat' or sys.exc_info()[0]:
            print(f'# {method} id=1 bytes={received} skipped={skipped} '
                  f'time={time.monotonic() - start:.3f}s', flush=True)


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
        result = reply(link, method)
    slowest = max(slowest, time.monotonic() - start)
    return result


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


def shape(classic):
    """The first page of Home: the one of before 3.1, with one folder at a time, or the one with every row."""
    do('ActivateWindow(skinsettings)', 0.7)
    do('Skin.SetBool(hades_classic_home)' if classic else 'Skin.Reset(hades_classic_home)')
    do('ActivateWindow(home)', 1)
    home()


def setup():
    for addon in (CATALOG, OTHER, SHELVES, ASKS, 'skin.hades'):
        rpc('Addons.SetAddonEnabled', addonid=addon, enabled=True)
    with open(f'{LOGS}/kodi.log', encoding='utf-8', errors='replace') as file:
        skins = re.findall(r'load skin from: \S*/(skin\.\w+)/', file.read())
    check('the skin', skins[-1:] == ['skin.hades'] and rpc(
        'Settings.GetSettingValue', setting='lookandfeel.skin').get('value') == 'skin.hades', skins)
    check('the add-ons', all(true(f'System.AddonIsEnabled({addon})') for addon in (CATALOG, OTHER, SHELVES)))
    check('a page with nothing yet', until(lambda: info(HOME % 'first.Shows') == 'nothing', 10))
    shape(classic=True)


def lower_source():
    """Use the only pinned row, then leave it on its first action for the rest of folders()."""
    setting = 'Skin.HasSetting(hades_lower_menu)'
    skin = 'Window.IsActive(skinsettings) + !System.HasActiveModalDialog'
    local = ('Window.IsActive(home) + !System.HasActiveModalDialog + '
             'String.IsEqual(Container(9000).ListItem.Property(id),hades)')
    props = [HOME % name for name in ('Count', 'Index', 'State', 'Label')]
    films = ['1', '1', 'ready', 'Test Catalogue / Films']

    def require(label, good):
        check(label, good)
        if not good:
            raise SystemExit  # Do not keep sending keys to an unexpected window.

    def at(control):
        if not true(f'{local} + Control.HasFocus({control})'):
            return False
        if control in (28112, 28113):
            return info(*props, 'Container(28113).NumItems') == films + ['16']
        return info(*props) == ['1', '', '', '']

    def move(button, control):
        key(button)
        require(f'{button} reaches {control} on Home', until(lambda: at(control)))

    def position(lower):
        do('ActivateWindow(skinsettings)', 0.7)
        require('skin settings opened', until(lambda: true(skin)))
        do('SetFocus(9000,3,absolute)')
        require('General', until(lambda: true(f'{skin} + Container(9000).HasFocus(1)')))
        do('SetFocus(710)')
        require('plot switch', until(lambda: true(f'{skin} + Control.HasFocus(710)')))
        switch = f'{skin} + Control.HasFocus(711)'
        for _ in range(4):  # (there can be others of the plot between them)
            key('Down')
            if true(switch):
                break
        require('menu position after Plot', until(lambda: true(switch)) and true(setting) != lower)
        key('Select')
        require('menu position changed', until(lambda: true(switch) and true(setting) == lower))
        move('Back', 9000)
        require('menu position on return', true(setting) == lower)

    def picture(name):
        shot(name)
        path = f'/storage/shots/{name}.png'
        require(name, os.path.isfile(path) and os.path.getsize(path) > 4096)

    def enter(button):
        move(button, 28102)
        move('Down', 28105)
        move('Down', 28112)
        move('Right', 28113)

    require('the only row starts with the menu on top', until(lambda: at(28112)) and not true(setting))
    runs = log()
    first = info('Container(28113).ListItem.Label')
    move('Back', 28105)
    move('Back', 9000)
    position(True)
    enter('Up')
    picture('18-lower-source')
    move('Down', 9000)
    picture('19-lower-return')
    enter('Up')
    move('Back', 28105)
    move('Back', 9000)
    position(False)
    enter('Down')
    move('Down', 28105)
    move('Down', 28112)
    require('the same row without another request', first.startswith('Film ') and
            info('Container(28113).ListItem.Label') == first and log() == runs and not true(setting))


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
    lower_source()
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
          info(HOME % 'Message') == 'The add-on is not responding')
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


def asks():
    """(3.1) An add-on that waits for Kodi lets the one that Kodi waits for work. Where it does not, both wait for
    ever and so does everything else: nothing more is asked then."""
    do(f'ActivateWindow(Videos,plugin://{CATALOG}/?go=soon,return)', 1)
    check('the folder that takes two seconds',
          until(lambda: true('Integer.IsEqual(Container.NumItems,3) + !Container.IsUpdating'), 15))
    runs = log().count('run soon')
    do(f'RunScript({ASKS})', 0)
    good = until(lambda: log(ASKS) == ['done'], 25)
    check('a script has it read again, and waits for it', good, log(ASKS) + log()[-2:])
    if not good:
        raise SystemExit
    check('and it was read', log().count('run soon') == runs + 1, log()[-3:])
    home()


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
    check('back to the page of the search', true('Window.IsActive(hadessearch)') and
          until(lambda: info(PAGE % 'Last.1') == 'matrix', 4) and not true('Window.IsActive(virtualkeyboard)'))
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


def waits():
    """(3.1) After Kodi starts again, on the page with every row: no add-on runs until somebody is there."""
    until(lambda: info(HOME % 'first.Shows') == 'rows', 60)
    time.sleep(12)
    check('no add-on starts with the page of every row', not log() and not log(OTHER) and not log(SHELVES),
          log() + log(OTHER) + log(SHELVES))
    key('Down')
    check('they are asked once somebody is there', until(lambda: 'run films' in log(), 10), log())
    shape(classic=True)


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
    category_order()


def category_order():
    """Use the settings buttons, then return to Home without setting its focus by hand."""
    bar = 'Window.IsActive(home) + Control.HasFocus(9000)'
    item = 'Container(9000).ListItem.'
    slot = 'Container(9000).ListItemAbsolute(3).'
    reset = 'Restore default order'

    def require(label, good, more=''):
        check(label, good, more)
        if not good:
            raise SystemExit  # Never send the next key to an unexpected window.

    def tabs():
        labels = (f'Container(9000).ListItemAbsolute({i}).Property(id)' for i in range(17))
        count, *names = info('Container(9000).NumItems', *labels)
        return names[:int(count or 0)]

    def settings(button=6142):
        do('ActivateWindow(skinsettings)', 0.7)
        do('SetFocus(9000,4,absolute)', 0.3)
        require('Main menu items', true('Container(9000).HasFocus(2)'))
        do(f'SetFocus({button})', 0.4)
        require(f'skin settings button {button}',
                true(f'Window.IsActive(skinsettings) + Control.HasFocus({button})'))
        key('Select')

    def back(label, expected, selected):
        require('back in skin settings', until(lambda: true(f'Window.IsActive(skinsettings) + !{DIALOG}')))
        key('Back', 0.7)
        require('the menu has focus', until(lambda: true(bar)))
        now = (tabs(), info(item + 'Property(id)'))
        require(label, now == (expected, selected), now)

    def pins():
        return info(HOME % 'Count', HOME % 'Search', HOME % 'movies.Count', HOME % 'movies.1.Label')

    section(2)
    original, sources = tabs(), pins()
    require('the default categories', true(bar) and original[:4] == ['hades', 'movies', 'tvshows', 'music'] and
            info(item + 'Property(id)') == 'tvshows', original)
    settings()
    pick('Movies')
    require('the second list is open', true('Window.IsActive(selectdialog)'))
    key('Back')
    back('cancel a move', original, 'tvshows')

    moved = ['hades', 'tvshows', 'movies', *original[3:]]
    settings()
    pick('Movies')
    pick('Before Music')
    back('TV shows keeps focus at its new position', moved, 'tvshows')
    key('Right')
    require('Right goes to Movies with the same rows and search', true(bar) and
            info(item + 'Property(id)', item + 'Label', item + 'Property(menu_id)') ==
            ['movies', 'Movies', '5000'] and pins() == sources)
    shot('17-reordered')
    settings(612)
    back('hide the previous category', ['hades', *moved[2:]], 'movies')
    settings(611)
    back('hide the selected category', ['hades', *moved[3:]], 'music')
    settings(611)
    back('show Movies without taking focus', ['hades', *moved[2:]], 'music')
    settings(612)
    back('both return to their new positions', moved, 'music')

    settings()
    pick(reset)
    pick('Cancel')
    back('cancel restoring the order', moved, 'music')
    settings()
    pick(reset)
    pick(reset)
    back('restore the entire default order', original, 'music')
    restored = pins()
    require('the rows and search are still in place', restored == sources, restored)

    # Two different add-ons offer a folder called Films. The tabs are named after the add-ons.
    first, second = 'Test Catalogue', 'Other Catalogue'
    a, b = f'plugin://{CATALOG}/', f'plugin://{OTHER}/'
    for name in (first, second):
        add('Films', addon=name, kind=f'In its own menu entry: {name}')
    require('two add-on tabs', until(lambda: true('Window.IsActive(home)') and
            tabs() == [*original[:3], 'own1', 'own2', *original[3:]]))
    do('SetFocus(9000,4,absolute)', 0.25)
    fields = (item + 'Property(id)', item + 'Label', slot + 'Property(id)', slot + 'Label',
              HOME % 'own1.Label', HOME % 'own1.Path', HOME % 'own2.Label', HOME % 'own2.Path')
    now = info(*fields)
    require('the second add-on is selected', true(bar) and
            now == ['own2', second, 'own1', first, first, a, second, b], now)

    def change(addon, enabled, label, expected):
        # Take the first sample with the new path. Waiting for the label as well would hide a stale label.
        start = time.monotonic()
        rpc('Addons.SetAddonEnabled', addonid=addon, enabled=enabled)
        while True:
            sample = info(*fields)
            elapsed = time.monotonic() - start
            if (sample[5] == expected[5] and sample[2]) or elapsed >= 10:
                break
            time.sleep(0.04)
        print(f'# {label} after {elapsed:.3f}s: {sample}', flush=True)
        require(label, sample == expected and true(bar), sample)

    def open_tab(addon):
        runs = len(log(addon))
        key('Select', 0.1)
        root = [addon, f'plugin://{addon}/']
        require(f'OK opens {addon}', until(lambda: info('Container.PluginName', 'Container.FolderPath') == root and
                'run root' in log(addon)[runs:], 15))
        key('Back', 0.8)
        require('back on the same add-on', until(lambda: true(bar) and
                info(item + 'Property(id)', HOME % 'own1.Path') == ['own1', root[1]]))

    try:
        change(CATALOG, False, 'the name follows the new path in the first slot',
               ['own1', second, 'own1', second, second, b, '', ''])
        open_tab(OTHER)
        change(OTHER, False, 'the last add-on leaves and focus falls to Music',
               ['music', 'Music', 'music', 'Music', '', '', '', ''])
        change(CATALOG, True, 'the hidden slot returns with its new name and path',
               ['music', 'Music', 'own1', first, first, a, '', ''])
        key('Left')
        require('Left reaches the returning add-on', true(bar) and
                info(item + 'Property(id)', item + 'Label') == ['own1', first])
        open_tab(CATALOG)
    finally:
        for addon in (CATALOG, OTHER):
            if not true(f'System.AddonIsEnabled({addon})'):
                rpc('Addons.SetAddonEnabled', addonid=addon, enabled=True)
    require('both add-ons return in their original order', until(lambda: info(*fields) ==
            ['own1', first, 'own1', first, first, a, second, b]))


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
          info(LINE % 'Label2') == 'The add-on needs your input' and true('Window.IsActive(hadesrows)') and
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


def first():
    """(3.1) The first page with every row: those of the add-ons, and what goes on."""
    global slowest
    slowest = 0.0
    mode('')
    shape(classic=False)
    do('SetFocus(9000,0,absolute)', 1)
    until(lambda: info(HOME % 'first.Shows') == 'rows', 10)
    places = {row(n, 'Label', 'first'): n for n in range(1, 16)}
    films = places.get('Films', 1)
    # Its twenty films and the card for all. (The list of a row that is ready gets them in the next frame.)
    cards = f'Container({37001 + films * 10}).NumItems'
    check('the rows of the add-ons', 'Broken' in places and until(lambda: row(films, 'State', 'first') == 'ready', 20) and
          until(lambda: info(cards) == '21', 3), [places, row(films, 'State', 'first'), info(cards)])
    check('with what the one in focus is at the top', until(lambda: info('Container(28210).ListItem.Label').startswith('Film '), 5),
          info('Container(28210).ListItem.Label'))
    shot('20-first')

    # An episode seen to the end: the next one is looked for in its folder, once.
    do(f'ActivateWindow(Videos,"plugin://{SHELVES}/?go=episodes&show=2",return)', 2)
    for _ in range(10):
        if info('ListItem.Title') == 'Chapter 2':
            break
        key('Down', 0.2)
    key('Select', 1)
    check('an episode plays', until(lambda: true('Player.HasVideo'), 15) and log(SHELVES)[-1] == 'run play 2 1', log(SHELVES)[-2:])
    until(lambda: rpc('Player.GetProperties', playerid=1, properties=['percentage']).get('percentage', 0) > 1, 10)
    rpc('Player.Seek', playerid=1, value={'percentage': 95})
    until(lambda: rpc('Player.GetProperties', playerid=1, properties=['percentage']).get('percentage', 0) > 94, 10)
    time.sleep(1)
    do('PlayerControl(Stop)', 1.5)
    runs = len(log(SHELVES))
    home()
    do('SetFocus(9000,0,absolute)', 1)
    card = 'Container(37012).ListItemAbsolute(0).'
    fields = (card + 'Property(Continue.Why)', card + 'TVShowTitle', card + 'Season', card + 'Episode', card + 'Title')
    check('and the next one goes on', until(lambda: info(*fields) == ['next', 'Cold Orbit', '3', '3', 'Chapter 3'], 20),
          info(*fields))
    check('looked for once', log(SHELVES)[runs:].count('run episodes 2') == 1, log(SHELVES)[runs:])
    do('SetFocus(37012)', 1)
    check('it is what the page tells', until(lambda: info('Container(28210).ListItem.Title') == 'Chapter 3', 5))
    shot('21-goes-on')
    key('Select', 1)
    check('OK plays it', until(lambda: true('Player.HasVideo'), 15) and log(SHELVES)[-1] == 'run play 2 2', log(SHELVES)[-2:])
    do('PlayerControl(Stop)', 1.5)
    home()
    do('SetFocus(37012)', 1)
    check('it can be taken out', true('Control.HasFocus(37012)') and menu('Remove from this row') and
          until(lambda: row(1, 'State', 'first') == 'hidden', 5), row(1, 'State', 'first'))
    check('and the focus is still seen', until(lambda: info('System.CurrentControlID') not in ('', '0', '37012'), 3))
    check('Kodi never stopped with this page', slowest < 1.0, f'{slowest:.2f} s')


def film():
    """(3.0.1) The button of the film goes with it: the one that takes the focus then is the menu."""
    home()
    rpc('Player.Open', item={'file': '/storage/.kodi/addons/plugin.video.hades.shelves/clip.avi'})
    check('the clip started', until(lambda: true('Player.HasVideo'), 10))
    check('Kodi accepted repeat', rpc('Player.SetRepeat', playerid=1, repeat='one') == 'OK')
    check('repeat is set', rpc('Player.GetProperties', playerid=1,
                                properties=['repeat']).get('repeat') == 'one')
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
