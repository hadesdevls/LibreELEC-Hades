# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades: the check of the picture and the sound asked for from the settings of the skin (LibreELEC-settings-9979), with
# stand-ins for Kodi: RunScript(service.libreelec.settings,check) asks the service for it, and the add-on on its own for
# its window, as before; the service starts it without that window, or opens the window where a code locks it, where
# there is nothing to check with, or where it is not there yet; one check at a time; and the window comes back only
# after a check that was started in it. The skin asks for it with that very command.
# usage: check_from_skin_test.py <the add-on> <xml of the skin of Hades>
import ast
import os
import runpy
import sys
import threading
import time
import types
import xml.etree.ElementTree as ET

ADDON, SKIN = sys.argv[1:3]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- what the add-on sends when it is run
sent = []


class Socket:
    AF_UNIX = SOCK_STREAM = 0

    def __init__(self, *a):
        pass

    def connect(self, path):
        check(path == '/var/run/service.libreelec.settings.sock', 'the socket of the service')

    def send(self, data):
        sent.append(data.decode())

    def close(self):
        pass


def of_the_add_on(*args):
    sent.clear()
    argv = sys.argv
    sys.argv = ['service.libreelec.settings', *args]
    fakes = {'socket': types.SimpleNamespace(socket=Socket, AF_UNIX=0, SOCK_STREAM=0),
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
    return list(sent)


check(of_the_add_on() == ['openConfigurationWindow'], 'the add-on on its own: its window')
check(of_the_add_on('check') == ['hades-check'], 'with "check": the check')
check(of_the_add_on('other') == ['openConfigurationWindow'], 'with anything else: its window')

asked = [e.text for item in ET.parse(os.path.join(SKIN, 'Settings.xml')).iter('item') for e in item.iter('onclick')]
check(asked.count('RunScript(service.libreelec.settings,check)') == 1 and
      asked.count('RunAddon(service.libreelec.settings)') == 1, 'the settings of the skin: the check, and the window')

# ---- the service
happened = []


class Monitor:
    def waitForAbort(self, t=0):
        time.sleep(t)
        return False

    def abortRequested(self):
        return False


log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: None,
                            log_function=lambda *a, **k: (lambda f: f))
oe = types.SimpleNamespace(xbmcm=Monitor(), openConfigurationWindow=lambda: happened.append('window'),
                           PIN=types.SimpleNamespace(isEnabled=lambda: False), dictModules={})
on_screen = []
for name, module in (('xbmc', types.SimpleNamespace(Monitor=Monitor, sleep=lambda ms: None,
                                                    getCondVisibility=lambda c: bool(on_screen))), ('syspath', types.ModuleType('syspath')),
                     ('dbus_utils', types.ModuleType('dbus_utils')), ('log', log), ('oe', oe)):
    sys.modules[name] = module

# (the functions of modules/system.py that this is about: the module itself needs a whole system)
tree = ast.parse(open(os.path.join(ADDON, 'resources/lib/modules/system.py'), encoding='utf-8').read())
of = next(n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'system')
wanted = ('can_check', 'do_check_setup', 'run_check', 'CHECKING')
of.body = [n for n in of.body if getattr(n, 'name', None) in wanted or
           isinstance(n, ast.Assign) and n.targets[0].id in wanted]
of.bases = []
scope = {'log': log, 'oe': oe, 'os': os, 'threading': threading}
exec(compile(ast.Module([of], []), 'system.py', 'exec'), scope)
system = scope['system']()
system.CHECK_CLIPS, system.CHECK_STATE = os.path.dirname(os.path.abspath(ADDON)), '/state'

inside, go_on = threading.Event(), threading.Event()
go_on.set()


class CheckSetup:
    def __init__(self, clips, state):
        check((clips, state) == (system.CHECK_CLIPS, '/state'), 'the check with the clips of this system')

    def run(self):
        happened.append('check')
        inside.set()
        go_on.wait(10)


sys.modules['hades_check_ui'] = types.SimpleNamespace(CheckSetup=CheckSetup)
service = runpy.run_path(os.path.join(ADDON, 'service.py'))
thread = service['Service_Thread'].__new__(service['Service_Thread'])
threading.Thread.__init__(thread)
oe.dictModules['system'] = system


def of_the_service():
    happened.clear()
    thread.hades_check()
    return list(happened)


check(of_the_service() == ['check'], 'the service: the check, and no window before or after it')
oe.PIN.isEnabled = lambda: True
check(of_the_service() == ['window'], 'locked with a code: the window, which asks for it')
oe.PIN.isEnabled = lambda: False
clips, system.CHECK_CLIPS = system.CHECK_CLIPS, None
check(of_the_service() == ['window'], 'nothing to check with: the window')
system.CHECK_CLIPS = clips
del oe.dictModules['system']
check(of_the_service() == ['window'], 'the add-on not ready yet: the window, as ever')
oe.dictModules['system'] = system
# (oe.py makes the window as the add-on starts, and nobody has opened it: until 3.1.1 it was taken for an open one)
made = ast.parse(open(os.path.join(ADDON, 'resources/lib/oe.py'), encoding='utf-8').read())
check(any(isinstance(n, ast.Assign) and n.targets[0].id == 'winOeMain' for n in made.body
          if isinstance(n, ast.Assign) and isinstance(n.targets[0], ast.Name)), 'the add-on starts with a window made')
oe.winOeMain = types.SimpleNamespace(visible=False)
asked_at = time.monotonic()
check(of_the_service() == ['check'], 'a window that nobody has opened yet: the check')
check(time.monotonic() - asked_at < 0.5, '... at once')
oe.winOeMain, on_screen[:] = types.SimpleNamespace(visible=True), [1]
check(of_the_service() == [], 'the window open already: nothing on top of it')
on_screen.clear()
oe.winOeMain.close = lambda: setattr(oe, 'winOeMain', None)
check(of_the_service() == ['check'], 'one that Kodi closed without a word: the check')
oe.winOeMain = None

# one at a time, whoever asks
go_on.clear()
inside.clear()
happened.clear()
first = threading.Thread(target=thread.hades_check, daemon=True)
first.start()
check(inside.wait(10), 'one check goes on')
thread.hades_check()
check(happened == ['check'], '... and another one meanwhile does not start')
go_on.set()
first.join(10)
check(of_the_service() == ['check'], 'after it, there is another')

# from the window of the settings, as before: it closes, the check, and it comes back
happened.clear()
oe.winOeMain = types.SimpleNamespace(close=lambda: (happened.append('close'), setattr(oe, 'winOeMain', None)))
system.do_check_setup()
for t in threading.enumerate():
    if t is not threading.current_thread():
        t.join(10)
check(happened == ['close', 'check', 'window'], 'from the window: it closes, the check, and it comes back')

# a check that ends with an error does not leave the next one out
CheckSetup.run = lambda self: 1 / 0
of_the_service()
CheckSetup.run = lambda self: happened.append('check')
check(of_the_service() == ['check'], 'an error in a check: the next one starts as ever')

# what the service does with what it is sent
source = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
loop = source[source.index('message = (conn.recv(1024))'):source.index("if message == 'exit':")]
check("if message == 'hades-check':\n                threading.Thread(target=self.hades_check, daemon=True).start()" in loop,
      'the service starts it in a thread of its own, and goes on listening')
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
