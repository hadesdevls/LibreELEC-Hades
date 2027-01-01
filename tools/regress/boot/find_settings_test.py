# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: the settings of the LibreELEC settings add-on in the search of Kodi (LibreELEC-settings-9999, hades_find.py),
# with stand-ins for Kodi: what is told of them (the pages and the lines that this PC has, never what is hidden nor what
# they are set to, and once), and the line that was chosen there: it goes from the add-on to its service and from this to
# the window, which opens on its page and on it, or on what brings it where it is not there, or goes to it if it is open.
# usage: find_settings_test.py <the add-on>
import ast
import importlib.util
import json
import os
import runpy
import sys
import threading
import types

ADDON = sys.argv[1]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- what is told
def module(menu, struct, enabled=True):
    return types.SimpleNamespace(ENABLED=enabled, menu=menu, struct=struct)


def page(name, loader='menu_loader', kind='list', **more):
    return {'name': name, 'menuLoader': loader, 'listTyp': kind, **more}


SECRET = 'my living room'
modules = {
    'system': module({'2': page(32002, InfoText=702)}, {
        'ident': {'order': 1, 'name': 32189, 'settings': {
            'hostname': {'order': 1, 'name': 32190, 'value': SECRET, 'InfoText': 710}}},
        'power/now': {'name': 32500, 'settings': {
            'sleep, deep': {'name': 'Sleep: on', 'menuname': 32501, 'value': '1'},
            'usb': {'name': 32502, 'value': '0', 'parent': {'entry': 'sleep, deep', 'value': ['1']}},
            'gone': {'name': 32503, 'value': '1', 'hidden': 'true'}}},
        'not here': {'name': 32600, 'hidden': 'true', 'settings': {'x': {'name': 32601, 'value': ''}}}}),
    'bluetooth': module({'6': page(32331, kind='bluetooth', InfoText=704)}, {'x': {'name': 1, 'settings': {'y': {'name': 2, 'value': ''}}}}),
    'updates': module({'3': {'name': 32005}}, {}),
    'off': module({'4': page(32004)}, {}, enabled=False),
    'none': None}
oe = types.SimpleNamespace(dictModules=modules)
properties = []
home = types.SimpleNamespace(setProperty=lambda key, value: properties.append((key, value)))
sys.modules['oe'] = oe
sys.modules['xbmc'] = types.SimpleNamespace(sleep=lambda ms: rows_wait())
sys.modules['xbmcgui'] = types.SimpleNamespace(Window=lambda number: home if number == 10000 else None)
path = os.path.join(ADDON, 'resources/lib/hades_find.py')
if not os.path.exists(path):
    check(False, 'nothing of these settings is told to the search')
    print(f'{fails} FAILED')
    sys.exit(1)
spec = importlib.util.spec_from_file_location('hades_find', path)
find = importlib.util.module_from_spec(spec)
spec.loader.exec_module(find)
sys.modules['hades_find'] = find

find.tell()
check(len(properties) == 1 and properties[0][0] == 'Hades.LibreELEC.Settings', 'it is told to Home, where Kodi reads it')
told = json.loads(properties[0][1]) if properties else []
at = {setting['name']: setting for setting in told}
check([s['name'] for s in told] == [32190, 32501, 32502, 32331, 32002], 'the lines of the pages that there are, and the pages after them')
check(at.get(32190) == {'at': 'system/menu_loader/ident/hostname', 'name': 32190, 'help': 710, 'page': 32002, 'group': 32189},
      'a line: where it is, and the numbers of its name, its help, its page and its group')
check(at.get(32331) == {'at': 'bluetooth/menu_loader', 'name': 32331, 'help': 704}, 'a page')
check(SECRET not in properties[0][1], 'never what they are set to')
check(at.get(32501, {}).get('at') == 'system/menu_loader/power%2Fnow/sleep%2C%20deep', 'nothing in a name breaks the place, nor the command that takes it')
find.tell()
check(len(properties) == 1, 'the same is not told twice')
modules['system'].struct['power/now']['settings']['gone'].pop('hidden')
find.tell()
check(len(properties) == 2 and 32503 in [s['name'] for s in json.loads(properties[1][1])], 'what this PC turns out to have is told then')
modules['system'].struct['power/now']['settings']['gone']['hidden'] = 'true'


# ---- to its line
class Rows:
    '''A list of Kodi: what is selected is so a moment later'''

    def __init__(self, *rows):
        self.rows, self.at, self.next = rows, 0, 0

    def size(self):
        return len(self.rows)

    def getListItem(self, row):
        return types.SimpleNamespace(getProperty=lambda name: self.rows[row].get(name, ''))

    def selectItem(self, row):
        self.next = row

    def getSelectedPosition(self):
        return self.at


class Window:
    guiMenList, guiList = 1000, 1100

    def __init__(self):
        self.lists = {1000: Rows({'modul': 'bluetooth', 'menuLoader': 'menu_loader'}, {'modul': 'system', 'menuLoader': 'other'},
                                 {'modul': 'system', 'menuLoader': 'menu_loader'}), 1100: Rows()}
        self.focus = []

    def getControl(self, number):
        return self.lists[number]

    def setFocusId(self, number):
        self.focus.append(number)

    def onFocus(self, number):
        # (as in oeWindows.py: the page that is selected puts its lines)
        if number == 1000 and self.lists[1000].at == 2:
            self.lists[1100] = Rows({}, {'category': 'ident', 'entry': 'hostname'}, {}, {'category': 'power/now', 'entry': 'first'},
                                    {'category': 'power/now', 'entry': 'sleep, deep'},
                                    {'category': 'power/now', 'entry': 'last'})


def rows_wait():
    for rows in window.lists.values():
        rows.at = rows.next


def went(where):
    global window
    window = Window()
    find.go(window, where)
    return window.lists[1000].at, window.lists[1100].at, window.focus[-1:]


check(went('system/menu_loader/ident/hostname') == (2, 1, [1100]), 'to its page and to its line')
check(went('system/menu_loader/power%2Fnow/sleep%2C%20deep') == (2, 4, [1100]), 'whatever there is in its name')
check(went('system/menu_loader/power%2Fnow/usb') == (2, 4, [1100]), 'one that is not there for another one that is off: to that one')
check(went('system/menu_loader/power%2Fnow/no-more') == (2, 3, [1100]), 'one that is not there any more: to its group')
check(went('system/menu_loader/no-more/x') == (2, 0, [1000]), 'nor its group: to its page')
check(went('bluetooth/menu_loader') == (0, 0, [1000]), 'a page')
check(went('no-more/menu_loader/x/y') == (0, 0, []), 'a page that is not there: the window as it opens')


# ---- from the search to the window
def of_the_add_on(*args):
    sent, argv = [], sys.argv
    sys.argv = ['service.libreelec.settings', *args]
    socket = types.SimpleNamespace(connect=lambda path: None, send=lambda data: sent.append(data.decode()), close=lambda: None)
    fakes = {'socket': types.SimpleNamespace(socket=lambda *a: socket, AF_UNIX=0, SOCK_STREAM=0),
             'xbmc': types.SimpleNamespace(executebuiltin=lambda c: sent.append(c)),
             'xbmcaddon': types.SimpleNamespace(Addon=lambda id: types.SimpleNamespace(
                 getAddonInfo=lambda k: '/a', getLocalizedString=lambda n: str(n)))}
    kept = {name: sys.modules.get(name) for name in fakes}
    sys.modules.update(fakes)
    try:
        runpy.run_path(os.path.join(ADDON, 'default.py'))
    finally:
        sys.argv = argv
        for name, module in kept.items():
            sys.modules.pop(name) if module is None else sys.modules.__setitem__(name, module)
    return sent


check(of_the_add_on('open', 'system/menu_loader/ident/hostname') == ['hades-open system/menu_loader/ident/hostname'], 'the add-on: what was chosen')
check(of_the_add_on('open') == ['openConfigurationWindow'], 'with nothing chosen: its window')
check(of_the_add_on('check') == ['hades-check'] and of_the_add_on() == ['openConfigurationWindow'], 'and the rest as before')

happened = []


class Monitor:
    pass


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: happened.append(m), log_function=lambda *a, **k: (lambda f: f))
oe.xbmcm, oe.openConfigurationWindow = Monitor(), lambda where=None: happened.append(('open', where))
on_screen, asked = set(), []
sys.modules.update(xbmc=types.SimpleNamespace(Monitor=Monitor, getCondVisibility=lambda condition: asked.append(condition) or condition in on_screen,
                                               sleep=lambda ms: happened.append('waits')), syspath=types.ModuleType('syspath'), dbus_utils=types.ModuleType('dbus_utils'), log=log)
service = runpy.run_path(os.path.join(ADDON, 'service.py'))
thread = service['Service_Thread'].__new__(service['Service_Thread'])
threading.Thread.__init__(thread)
find.go = lambda window, where: happened.append(('go', where))


MAIN, WIZARD = (f'Window.IsActive(service-LibreELEC-Settings-{name}.xml)' for name in ('mainWindow', 'wizard'))


def of_the_service(window, on=(MAIN,), where=('a/b',)):
    happened.clear()
    on_screen.clear()
    on_screen.update(on)
    oe.winOeMain = window
    thread.hades_open(*where)
    return list(happened)


check(of_the_service(None) == [('open', 'a/b')], 'the service: the window, on what was chosen')
check(of_the_service(types.SimpleNamespace(visible=False)) == [('open', 'a/b')], '... also after another one that was closed')
check(of_the_service(types.SimpleNamespace(visible=True, wanted=None)) == [('go', 'a/b')], 'the window is open: it goes there')
check(of_the_service(types.SimpleNamespace(visible=True), on=(WIZARD,)) == [], 'the wizard: nothing')
check(of_the_service(types.SimpleNamespace(visible=True, wanted=None), where=()) == [], 'asked for with nothing chosen while it is open: it stays as it is')
check(of_the_service(None, where=()) == [('open', None)], '... and when it is not: the window')


# Kodi closed it, and nobody told it: Dialog.Close(all,true)
SAID = 'Kodi closed the window of the settings'


class Closed:
    visible, wanted, ends = True, None, 0

    def close(self):
        happened.append('close')
        self.ends or self.end()

    def end(self):
        # (openConfigurationWindow(), after its doModal())
        del oe.winOeMain


check(of_the_service(Closed(), on=()) == [SAID, 'close', ('open', 'a/b')], 'the window that Kodi closed: what opened it ends, and it opens again')
check(of_the_service(Closed(), on=(), where=()) == [SAID, 'close', ('open', None)], '... also from the menu, with nothing chosen')
slow = Closed()
slow.ends = 3
waits = sys.modules['xbmc'].sleep


def later(ms):
    waits(ms)
    slow.ends -= 1
    slow.ends or slow.end()


service['xbmc'].sleep = later
check(of_the_service(slow, on=()) == [SAID, 'close', 'waits', 'waits', 'waits', ('open', 'a/b')], '... after what opened it has ended, not before')
service['xbmc'].sleep = waits
stuck = Closed()
stuck.end = lambda: None
check(of_the_service(stuck, on=()) == [SAID, 'close'] + ['waits'] * 50 + [('open', 'a/b')], '... and where that does not end, 5 s later all the same')
del oe.winOeMain
find.tell = lambda: 1 / 0
happened.clear()
service['tell_settings']()
check(len(happened) == 1, 'an error in this does not stop the service: it is written down')

source = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
loop = source[source.index('message = (conn.recv(1024))'):source.index("if message == 'exit':")]
check("threading.Thread(target=self.hades_open, args=(message.partition(' ')[2],), daemon=True).start()" in loop,
      'it does it in a thread of its own, and goes on listening')
check("if message == 'openConfigurationWindow':" in loop and 'threading.Thread(target=self.hades_open).start()' in loop,
      '... and so with the window from the menu')
names = service['Service_Thread'].HADES_WINDOWS
made = open(os.path.join(ADDON, 'resources/lib/oe.py'), encoding='utf-8').read()
check(all(f"('{name}'," in made for name in names) and len(names) == 2, 'the windows that are looked for are those that are opened')
start = source[source.index('oe.load_modules()'):]
check(start.index('oe.start_service()') < start.index('tell_settings()') < start.index('service_thread.start()'), 'and tells them as soon as it is ready')

# (the window needs a whole Kodi: what is about this, read)
tree = ast.parse(open(os.path.join(ADDON, 'resources/lib/oeWindows.py'), encoding='utf-8').read())
main = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'mainWindow')
methods = {n.name: ast.unparse(n) for n in main.body if isinstance(n, ast.FunctionDef)}
check('self.wanted = None' in methods['__init__'] and 'hades_find.go(self, wanted)' in methods['onInit'].splitlines()[-1],
      'the window goes to what was chosen, after its pages are there')
check(any('hades_find.tell()' in text for text in methods.values()), 'and a page that is opened tells what of it there is')
opened = ast.unparse(next(n for n in ast.parse(open(os.path.join(ADDON, 'resources/lib/oe.py'), encoding='utf-8').read()).body
                          if isinstance(n, ast.FunctionDef) and n.name == 'openConfigurationWindow'))
check(0 < opened.index('PIN') < opened.index('winOeMain.wanted = where') < opened.index('winOeMain.doModal()'), 'with a code in these settings, it is asked first')
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
