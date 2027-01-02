# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# Hades (3.1.1): the LibreELEC settings add-on with a server that does not answer, or not as it should
# (LibreELEC-settings-9999-23): oe.load_url(), oe.download_file(), the two questions of timezone.py and the threads of
# updates.py, with the real oe.py and a server of its own on this machine. Each of them ends: with what there is, or with nothing and the reason in the log;
# a download is the whole file or none, and its window goes in any case.
# usage: slow_server_test.py <the add-on: its folder with resources/> <folder to work in>
import ast
import http.server
import os
import shutil
import sys
import threading
import time
import types

ADDON, WORK = (os.path.abspath(a) for a in sys.argv[1:3])
shutil.rmtree(WORK, ignore_errors=True)
os.makedirs(WORK)
os.environ['XBMC_USER_HOME'] = WORK
fails = 0
logged, windows, said = [], [], []


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text, flush=True)


class Progress:
    def create(self, *a):
        windows.append('open')

    def update(self, *a):
        pass

    def iscanceled(self):
        return Progress.cancel

    def close(self):
        windows.append('closed')


Progress.cancel = False


class Monitor:
    def abortRequested(self):
        return False


def module(name, **has):
    sys.modules[name] = types.ModuleType(name)
    sys.modules[name].__dict__.update(has)


addon = types.SimpleNamespace(getAddonInfo=lambda what: ADDON if what == 'path' else what, getLocalizedString=lambda n: f'{n} %s' if n == 34022 else str(n),
                              getSetting=lambda k: '', setSetting=lambda k, v: None)
module('xbmc', getInfoLabel=lambda *a: '', Monitor=Monitor, log=lambda text, level=0: logged.append((level, text)), getLocalizedString=str)
module('xbmcaddon', Addon=lambda id=None: addon)
module('xbmcgui', Dialog=lambda: types.SimpleNamespace(ok=lambda *a: said.append(a), notification=lambda *a: said.append(a)),
       DialogProgress=Progress)
module('ravel', ErrorReturn=type('ErrorReturn', (Exception,), {}))
module('oeWindows', mainWindow=lambda *a, **k: types.SimpleNamespace(visible=False))
sys.path.insert(0, os.path.join(ADDON, 'resources', 'lib'))
import log  # noqa: E402
import oe  # noqa: E402
import timezone  # noqa: E402

DATA = bytes(range(32, 127)) * 1078  # (text, so that a cut one could pass for a whole one)
waiting = threading.Event()


class Server(http.server.BaseHTTPRequestHandler):
    def log_message(self, *a):
        pass

    def do_GET(self):
        what = self.path.strip('/')
        out = self.wfile
        if what == 'nothing':  # (the request is taken, and not a word comes)
            waiting.wait(30)
            return
        if what == 'noise':
            out.write(b'\x00\x01 this is no answer\r\n\r\n')
            return
        if what == 'missing':
            self.send_error(404)
            return
        body = {'text': b' what it says \n', 'bytes': b'\xff\xfe\xff', 'data': DATA, 'cut': DATA, 'stuck': DATA, 'word': DATA, 'drips': b'x' * 1000,
                'unsized': DATA}[what]
        self.send_response(200)
        if what != 'unsized':
            self.send_header('Content-Length', str(len(body)))
        self.end_headers()
        if what == 'cut':
            out.write(body[:5000])
        elif what in ('stuck', 'word'):
            out.write(body[:5000 if what == 'stuck' else 10])
            out.flush()
            waiting.wait(30)
        elif what == 'drips':
            try:
                for i in range(300):
                    out.write(body[i:i + 1])
                    out.flush()
                    if waiting.wait(0.1):
                        break
            except OSError:
                pass
        else:
            out.write(body)


server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Server)
server.daemon_threads = True
server.handle_error = lambda *a: None
threading.Thread(target=server.serve_forever, daemon=True).start()
ADDRESS = f'http://127.0.0.1:{server.server_port}/'
# (the limits of the program, shorter)
SILENT, ALL = getattr(oe, 'URL_SILENT', 0), getattr(oe, 'URL_ALL', 0)
check(5 <= SILENT <= 60 and SILENT <= ALL <= 300, f'there are limits, neither too soon nor too late ({SILENT} s, {ALL} s)')
oe.URL_SILENT, oe.URL_ALL = 0.5, 1.5


def ends(what, *args, **more):
    """what it gives, within 8 s: else 'for ever'"""
    given = []
    t = threading.Thread(target=lambda: given.append(what(*args, **more)), daemon=True)
    t.start()
    t.join(8)
    return given[0] if given else 'for ever'


def reason():
    return [text for level, text in logged if level >= 3]


check(ends(oe.load_url, ADDRESS + 'text') == 'what it says', 'what a server says is read')
for path, what in (('nothing', 'takes the request and says nothing'), ('noise', 'speaks something else'), ('missing', 'does not have it'),
                   ('cut', 'goes away in the middle'), ('stuck', 'stops in the middle'), ('drips', 'sends a byte now and then'),
                   ('bytes', 'sends what is no text')):
    logged.clear()
    given = ends(oe.load_url, ADDRESS + path)
    check(given is None, f'a server that {what}: nothing, and no wait without end ({given if given is None else str(given)[:20]})')
    check(len(reason()) == 1 and 'Error loading url' in reason()[0], f'  and the reason is in the log {[r.splitlines()[-1][:90] for r in reason()][:2]}')
check(ends(oe.load_url, 'http://127.0.0.1:1/') is None, 'no server at all')

there = os.path.join(WORK, 'update_file')


def left():
    return open(there, 'rb').read() if os.path.exists(there) else None


for silent in (False, True):
    how = 'by itself' if silent else 'with its window'
    for path, whole, what in (('data', True, 'a whole file'), ('unsized', True, 'one without its size'), ('cut', False, 'one that is cut'),
                              ('stuck', False, 'one that stops coming'), ('nothing', False, 'one that never comes'),
                              ('missing', False, 'one that is not there')):
        windows.clear()
        said.clear()
        given = ends(oe.download_file, ADDRESS + path, there, silent)
        ok = (given == there and left() == DATA) if whole else (given is None and left() is None)
        check(ok, f'{how}: {what}: {"all of it" if whole else "nothing of it"} ({str(given)[-20:]}, {len(left() or b"")} bytes left)')
        check(windows.count('open') == (0 if silent else 1) == windows.count('closed'), f'  and its window is gone {windows}')
        why = [] if silent or whole else [('32013', '34022 HTTP 404' if path == 'missing' else '34026')]
        check(said == why, f'  and it is {"said why" if why else "not said"} {said}')
        if os.path.exists(there):
            os.remove(there)
said.clear()
check(ends(oe.download_file, ADDRESS + 'data', os.path.join(WORK, 'no', 'folder')) is None, 'nowhere to save it: nothing')
Progress.cancel = True
given = ends(oe.download_file, ADDRESS + 'data', there, False)
check(given is None and left() is None, 'given up by the person: nothing of it is left')
Progress.cancel = False

real = timezone.urlopen


def slow(url, *args, timeout=None, **more):
    check(timeout is not None and 0 < timeout <= 15, f'the question of the time zone has a limit ({timeout} s)')
    return real(ADDRESS + slow.to, timeout=0.5 if timeout else 30)


timezone.urlopen = slow
for slow.to in ('nothing', 'word', 'bytes'):
    check(ends(timezone.guess_timezone) in (None, ''), f'and ends where the answer is {slow.to}')

# the threads of the updates: the modules are released while they ask a server, and they end as if nothing (the one of
# Kodi's main loop waits for them)
with open(os.path.join(ADDON, 'resources/lib/modules/updates.py'), encoding='utf8') as source:
    parts = [n for n in ast.parse(source.read()).body if isinstance(n, ast.ClassDef) and n.name.endswith('Thread')]
there = {'threading': threading, 'oe': oe, 'log': log, 'xbmc': types.SimpleNamespace(Player=lambda: types.SimpleNamespace(isPlaying=lambda: False))}
exec(compile(ast.Module(parts, []), 'updates.py', 'exec'), there)


class Updates:
    def asks(self, *args):
        oe.release()
        thread.stop()

    check_updates_v2 = hades_tell_result = asks

    def hades_wait(self, most):
        return most

    def hades_look_at_placed(self):
        pass


raised = []
threading.excepthook = lambda what: raised.append(repr(what.exc_value))
logged.clear()
for thread in (there['updateThread'](oe), there['hadesPlacedThread']()):
    oe.dictModules = {'updates': Updates()}
    thread.start()
    thread.join(5)
    wrong = (raised + [text for _, text in logged if 'Error' in text])[:1]
    check(not thread.is_alive() and not wrong, f'{type(thread).__name__}: the modules are gone while it asks: it ends, and says nothing {wrong}')
waiting.set()
print('ALL PASSED' if not fails else f'FAILED: {fails}', flush=True)
shutil.rmtree(WORK, ignore_errors=True)
os._exit(1 if fails else 0)
