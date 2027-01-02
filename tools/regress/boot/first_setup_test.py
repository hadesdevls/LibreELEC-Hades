# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.0): what was answered in the installer, put in place at the first start by the LibreELEC settings add-on
# (hades_setup.py, LibreELEC-settings-9945), with stand-ins for Kodi, for oe, for ConnMan and for the settings that it
# uses: what a file may say, and what it may not (it comes from outside); what is applied and in which order; that one
# thing that fails leaves the others and is asked; what is left in the file at each moment; the Wi-Fi, with the answer to
# ConnMan given once; the pages of the wizard (the real class of oeWindows.py) with and without answers; and service.py.
# usage: first_setup_test.py <the add-on: its folder with resources/> <work folder>
import ast
import hashlib
import json
import os
import re
import shutil
import sys
import types

ADDON, WORK = sys.argv[1], sys.argv[2]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0
sys.dont_write_bytecode = True


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


calls, state = [], {}


# ---- stand-ins
class Dialog:
    def create(self, *a):
        calls.append(('dialog',) + a)

    def update(self, *a):
        calls.append(('update',) + a)

    def close(self):
        calls.append(('close',))

    def iscanceled(self):
        state['asked'] = state.get('asked', 0) + 1
        return state.get('cancel_at') is not None and state['asked'] >= state['cancel_at']


def module(name, **kw):
    m = types.ModuleType(name)
    for k, v in kw.items():
        setattr(m, k, v)
    sys.modules[name] = m
    return m


LOG = []
module('log', INFO=1, ERROR=3, WARNING=2, DEBUG=0, log=lambda text, level=0: LOG.append(str(text)),
       log_function=lambda *a: (lambda f: f))
module('xbmcgui', DialogProgress=Dialog, WindowXMLDialog=object, Dialog=lambda: None, ListItem=None)
xbmc = module('xbmc', getCondVisibility=lambda c: state.get('has_language', False), executeJSONRPC=lambda q: '{"result": {"value": "resource.language.en_gb"}}',
              executebuiltin=lambda c: calls.append(('builtin', c)))


class Monitor:
    def waitForAbort(self, seconds):
        state['clock'] = state.get('clock', 0) + seconds
        for f in state.get('each_wait', []):
            f()
        return False


oe = module('oe', __cwd__=ADDON, xbmcm=Monitor(), settings={}, dictModules={}, BOOT_STATUS='NORMAL', ARCHITECTURE='',
            DISTRIBUTION='', VERSION='', BUILD='', XBMC_USER_HOME=WORK)
oe._ = lambda i: {34801: 'to %s', 34802: 'NOT FOUND %s', 34803: 'REFUSED %s'}.get(i, f'#{i}')
oe.read_setting = lambda m, s, default=None: oe.settings.get((m, s), default)
oe.write_setting = lambda m, s, v, main_node='settings': oe.settings.__setitem__((m, s), v)
oe.remove_node = lambda m: [oe.settings.pop(k) for k in list(oe.settings) if k[0] == m]
oe.get_service_state = lambda s: state['samba']['samba_autostart']['value'] if state.get('samba_starts', True) else '0'

kept = {'timezone': 'UTC', 'hostname': 'LibreELEC-Hades'}
module('timezone', list_timezones=lambda: ['Europe/Madrid', 'America/Argentina/Buenos_Aires', 'UTC'],
       get_timezone=lambda: kept['timezone'],
       set_timezone=lambda v: calls.append(('timezone', v)) or kept.__setitem__('timezone', v))


def set_hostname(v):
    calls.append(('hostname', v))
    if state.get('name_fails'):
        raise OSError('no space')
    kept['hostname'] = v


module('hostname', get_hostname=lambda: kept['hostname'], set_hostname=set_hostname)


class Services:
    def __init__(self):
        v = lambda x: {'value': x}
        self.struct = {'samba': {'settings': {'samba_autostart': v('0'), 'samba_secure': v('0'), 'samba_username': v('libreelec'),
                                              'samba_password': v('')}}}
        state['samba'] = self.struct['samba']['settings']

    def load_values(self):
        pass

    def initialize_samba(self):
        s = self.struct['samba']['settings']
        calls.append(('samba', s['samba_autostart']['value'], s['samba_secure']['value'], s['samba_password']['value']))
        s['samba_password']['value'] = s['samba_password']['value'] or 'made-by-samba-config'


class Connman:
    def __init__(self):
        self.agent = types.SimpleNamespace(answer=None)


# ConnMan: its services, and what comes of each connect
class Net:
    def __init__(self, *services):
        self.services = {f'/s{i}': dict(zip(('Type', 'Name', 'Security', 'Strength', 'State'), s)) for i, s in enumerate(services)}
        self.scans, self.asked, self.given = 0, [], []

    def manager_get_services(self):
        return list(self.services.items())

    def technology_wifi_scan(self):
        self.scans += 1
        if self.scans == state.get('seen_after'):
            self.services['/late'] = {'Type': 'wifi', 'Name': 'Casa', 'Security': ['psk'], 'Strength': 50, 'State': 'idle'}

    def service_connect(self, path):
        self.asked.append(path)
        answer = oe.dictModules['connman'].agent.answer
        self.given.append(list(answer) if answer else None)
        how = state.get('connect', 'online')
        if isinstance(how, Exception):
            raise how
        self.services[path]['State'] = how


def network(*services):
    net = Net(*services)
    sys.modules['dbus_connman'] = net
    oe.dictModules['connman'] = Connman()
    return net


sys.path.insert(0, LIB)
import hades_setup as hs  # noqa: E402

FILE = os.path.join(WORK, 'storage', '.hades-setup', 'answers')


def fresh(data=None, **kw):
    calls.clear()
    LOG.clear()
    state.clear()
    state.update(kw)
    oe.settings.clear()
    oe.BOOT_STATUS = 'NORMAL'
    kept.update({'timezone': 'UTC', 'hostname': 'LibreELEC-Hades'})
    oe.dictModules.clear()
    oe.dictModules['services'] = Services()
    shutil.rmtree(WORK, ignore_errors=True)
    os.makedirs(os.path.dirname(FILE), 0o700)
    if data is not None:
        with open(FILE, 'wb') as f:
            f.write(data)
    window.lang_new = ''


def there():
    return hs.read(FILE) if os.path.exists(FILE) else None


# ---- 1. what a file may say
def slot(*lines):
    data = b'hades-setup-slot 1\n' + b''.join((x if isinstance(x, bytes) else x.encode()) + b'\n' for x in lines)
    return data + b'\n' * (4096 - len(data))


ALL = {'language': 'es_es', 'timezone': 'Europe/Madrid', 'name': 'salon', 'wifi-name': 'Casa Ñandú', 'wifi-key': 'una clave = "larga"',
       'sharing': 'on', 'sharing-key': 'Clave.de_casa-1'}
check(hs.parse(hs.compose(ALL)) == ALL, '1: every field, there and back')
check(len(hs.compose(ALL)) == len(hs.compose({})) == 4096 and hs.compose({}) == slot(), '1: always 4096 bytes; the empty one, as mkimage makes it')
# (the installer for Windows and the one for Linux write these same bytes: their own tests have the same sums)
SUM = '4e508909146be85adb7e8080d4de8ca35bc08ee8e134fbe3d528302cd841b342'
check(hashlib.sha256(hs.compose(ALL)).hexdigest() == SUM, f'1: the bytes that the installers write ({hashlib.sha256(hs.compose(ALL)).hexdigest()})')
good = {
    'language': ['es_es', 'en_gb', 'ast_es', 'sr_rs@latin', 'eo'],
    'timezone': ['UTC', 'Europe/Madrid', 'America/Argentina/Buenos_Aires', 'Etc/GMT+12'],
    'name': ['tv', 'Hades-Salon', 'a' * 63, '4k'],
    'wifi-name': ['x', 'a b', 'ñ' * 16, ' con espacios ', 'a=b', '$(reboot)', '../../etc'],
    'wifi-key': ['12345678', 'a' * 63, 'f' * 64, 'con = y "comillas"', '$(reboot);`x`'],
    'sharing': ['on'],
    'sharing-key': ['12345678', 'a' * 32],
}
bad = {
    'language': ['', 'ES_ES', 'es_es/..', '../es_es', 'es-es', 'es_es ', 'es_es\r'],
    'timezone': ['', '/etc/passwd', '../../x', 'Europe/../x', 'A/B/C/D', 'a b', 'UTC;reboot', 'a' * 33, 'Europe/'],
    'name': ['', 'a', '-ab', 'ab-', 'a.b', 'a' * 64, 'a b', 'ñu', 'a_b', 'a;b', '$(x)'],
    'wifi-name': ['', 'ñ' * 17, 'a\tb', 'a\x7fb', 'a\x00b', 'a\u0085b'],
    'wifi-key': ['1234567', 'a' * 64 + 'b', 'g' * 64, 'contraseña', 'a\tbcdefgh'],
    'sharing': ['', 'ON', 'off', '1', 'on '],
    'sharing-key': ['1234567', 'a' * 33, 'con espacio', 'con"comilla', 'con=igual', '$(reboot)'],
}
needs = {'wifi-key': 'wifi-name=x', 'sharing-key': 'sharing=on'}
wrong = [(f, v) for f, vs in good.items() for v in vs if hs.parse(slot(*([needs[f]] if f in needs else []), f'{f}={v}')).get(f) != v]
check(not wrong, f'1: what each one may say {wrong}')
wrong = [(f, v) for f, vs in bad.items() for v in vs if f in hs.parse(slot(*([needs[f]] if f in needs else []), f'{f}={v}'))]
check(not wrong, f'1: what it may not is not taken {wrong}')
rest = hs.parse(slot('name=salon', 'autostart=/storage/x.sh', 'Name=other', b'\xff\xfe=1', b'wifi-name=\xff', 'nothing', '=x', '# name', 'timezone=UTC'))
check(rest == {'name': 'salon', 'timezone': 'UTC'}, f'1: a line of no field is left out, the others stay ({rest})')
check(hs.parse(slot('name=one', 'name=two', 'timezone=UTC')) == {'timezone': 'UTC'}, '1: one that is there twice: neither')
check(hs.parse(slot('wifi-key=12345678', 'sharing-key=12345678')) == {}, '1: a password of nothing')
check(not any(hs.parse(d) for d in (b'', slot('name=salon')[:-1], slot('name=salon') + b'\n', slot('name=salon').replace(b'slot 1', b'slot 2'),
                                    b'\0' * 4096)), '1: another size or another first line says nothing')

# ---- the window of the wizard: the real class, with controls that keep what they are told
defaults = module('defaults', wizard={'order': ['connman', 'system', 'netaccess', 'services']})
for name in ('os_tools', 'ui_tools', 'config'):
    if not os.path.exists(os.path.join(LIB, name + '.py')) or name not in sys.modules:
        module(name)
tree = ast.parse(open(os.path.join(LIB, 'oeWindows.py'), encoding='utf-8').read())
window = module('oeWindows')


class Control:
    def __init__(self, n):
        self.n = n

    def __getattr__(self, name):
        if name == 'setText':
            return lambda text: state.__setitem__('text', text)
        return lambda *a: None


class Base:
    def getControl(self, n):
        return Control(n)

    def setProperty(self, *a):
        pass

    def setFocusId(self, n):
        pass

    def getFocusId(self):
        return 1500

    def close(self):
        calls.append(('end',))


env = window.__dict__
home = types.SimpleNamespace(clearProperty=lambda name: None)
env.update({'xbmcgui': types.SimpleNamespace(WindowXMLDialog=Base, ListItem=lambda label: Control(0), Window=lambda n: home), 'lang_refused': set(), 'xbmc': xbmc, 'json': json, 'oe': oe, 'log': sys.modules['log'], 'defaults': defaults,
            'xbmcDialog': None, 'lang_new': '', 'strModule': '', 'prevModule': ''})
# (and the colours of its texts)
exec(compile(ast.Module([n for n in tree.body if getattr(n, 'name', '') in ('wizard', 'in_colours') or
                         isinstance(n, ast.Assign) and n.targets[0].id == 'COLOURS'], []), 'oeWindows.py', 'exec'), env)


class Page:
    ENABLED = True

    def __init__(self, name):
        self.name = name

    def do_init(self):
        pass

    def do_wizard(self):
        calls.append(('page', self.name))


def wizard(setup):
    '''The window with that setup, opened as Kodi opens it.'''
    window.strModule = window.prevModule = ''
    order = ['connman', 'system', 'netaccess', 'services', 'about']
    defaults.wizard['order'] = order[:-1]
    for name in order:
        oe.dictModules[name] = Page(name)
    w = window.wizard('x', ADDON, 'Default', oeMain=oe)
    w.setup = setup
    oe.winOeMain = w
    w.onInit()
    return w


def through(w):
    '''The pages that come with Next until the wizard ends.'''
    for _ in range(9):
        if ('end',) in calls:
            break
        w.onClick(1500)
    return [c[1] for c in calls if c[0] == 'page']


# ---- 2. the file: never through a link, nothing of it left
fresh(slot('name=salon'))
held = open(FILE, 'rb')
hs.keep_only({'language': 'es_es'}, FILE)
check(held.read() == slot('language=es_es') and os.stat(FILE).st_size == 4096, '2: written over in the blocks that it has')
hs.forget(FILE)
held.seek(0)
check(held.read() == slot() and not os.path.exists(os.path.dirname(FILE)), '2: written over, and it and its folder are gone')
held.close()
fresh()
other = os.path.join(WORK, 'other')
open(other, 'wb').write(slot('name=salon'))
os.symlink(other, FILE)
hs.keep_only({}, FILE)
check(hs.read(FILE) == {} and open(other, 'rb').read() == slot('name=salon'), '2: a link in its place: neither read nor written through')
hs.forget(FILE)
check(open(other, 'rb').read() == slot('name=salon') and not os.path.lexists(FILE), '2: ... and the link goes, not what it names')
fresh()
os.rmdir(os.path.dirname(FILE))
os.mkdir(os.path.join(WORK, 'folder'))
open(os.path.join(WORK, 'folder', 'answers'), 'wb').write(slot('name=salon'))
os.symlink(os.path.join(WORK, 'folder'), os.path.dirname(FILE))
hs.forget(FILE)
check(hs.read(FILE) == {} and open(os.path.join(WORK, 'folder', 'answers'), 'rb').read() == slot('name=salon'),
      '2: a link in the place of its folder: the same')
for left in (slot('wifi-name=Casa', 'wifi-key=12345678')[:2048], None):
    fresh(left)
    taken = hs.read(FILE)
    hs.forget(FILE)
    check(taken == {} and not os.path.exists(os.path.dirname(FILE)), f'2: half of a file, or none, as a power cut leaves them: not taken, and gone ({taken})')
fresh()
os.mkfifo(FILE)
check(hs.read(FILE) == {}, '2: a pipe in its place does not hold the start')

# ---- 3. applied
fresh(hs.compose({k: v for k, v in ALL.items() if not k.startswith('wifi')}))
s = hs.Setup(FILE)
s.apply()
check([c for c in calls if c[0] in ('timezone', 'hostname', 'samba')] ==
      [('timezone', 'Europe/Madrid'), ('hostname', 'salon'), ('samba', '1', '1', 'Clave.de_casa-1')], f'3: each one as its page sets it ({calls})')
check(oe.settings.get(('system', 'language')) == 'resource.language.es_es' and window.lang_new == 'resource.language.es_es' and s.language,
      '3: the language, as the first page keeps it')
check(s.skip == {'system'} and not s.tell_sharing and not s.said, '3: the page of the name and the zone is not asked')
check(there() == {'language': 'es_es'}, f'3: the passwords are gone from the file ({there()})')
check(calls[-1] == ('close',) and 'Clave' not in ' '.join(LOG), '3: nothing left on the screen, and no password in the log')
pages = through(wizard(s))
check(pages == ['connman', 'netaccess', 'services', 'about'], f'3: the wizard asks the rest ({pages})')
check(oe.settings.get(('hades', 'language')) == 'resource.language.es_es' and there() is None and [c for c in calls if c[0] == 'builtin'] == [('builtin', 'UpdateAddonRepos')],
      '3: the language is left said at its end, for hades_language to put it, and the file is gone')
fresh(slot('language=en_gb', 'timezone=Europe/Madrid'))
s = hs.Setup(FILE)
s.apply()
check(oe.settings.get(('system', 'language')) == '' and s.skip == set(), '3: English is no language of its own; the zone alone: its page is asked, with it')
fresh(slot('language=xx_xx', 'timezone=Europe/Atlantis', 'name=salon', 'sharing=on'), name_fails=True)
s = hs.Setup(FILE)
s.apply()
check(not s.language and window.lang_new == '' and not s.skip and kept['timezone'] == 'UTC' and state['samba']['samba_autostart']['value'] == '1',
      '3: a language or a zone that this system does not have, a name that fails: asked, and the rest is put in place')
check(s.tell_sharing, '3: sharing without a password of the person: how to get in is to be said')
check(through(wizard(s)) == ['connman', 'system', 'netaccess', 'services', 'about'], '3: ... every page of the wizard')
fresh(slot('sharing=on'), samba_starts=False)
s = hs.Setup(FILE)
s.apply()
check('first start: sharing: not put in place: the wizard asks for it' in LOG, '3: sharing that does not start is said in the log')
for what, data in (('nothing answered', slot()), ('no file', None), ('a file of something else', b'x' * 4096)):
    fresh(data)
    s = hs.Setup(FILE)
    s.apply()
    check(not calls and not s.skip and there() is None and through(wizard(s)) == ['connman', 'system', 'netaccess', 'services', 'about'],
          f'3: {what}: nothing on the screen, the whole wizard, and no file stays')

# ---- 4. the Wi-Fi
psk, no = ['psk'], ['none']


def wifi(net, *lines, **kw):
    fresh(slot('language=es_es', *lines), **kw)
    oe.dictModules['connman'] = Connman()
    real, hs.time = hs.time, types.SimpleNamespace(monotonic=lambda: state.get('clock', 0))
    started, hs.threading = hs.threading, types.SimpleNamespace(Thread=lambda target, daemon: types.SimpleNamespace(start=target))
    s = hs.Setup(FILE)
    try:
        s.apply()
    finally:
        hs.time, hs.threading = real, started
    return s


CASA = ('wifi-name=Casa', 'wifi-key=12345678')
net = network(('ethernet', 'Wired', [], 0, 'idle'), ('wifi', 'Casa', psk, 40, 'idle'), ('wifi', 'Casa', psk, 80, 'idle'), ('wifi', 'Otra', psk, 99, 'idle'))
s = wifi(net, *CASA)
check(net.asked == ['/s2'] and net.given == [['/s2', '12345678']] and s.skip == {'connman'} and there() == {'language': 'es_es'},
      f'4: the strongest one of its name, connected; its page is not asked, its password is gone from the file ({net.asked} {there()})')
check(('update', 60, 'to Casa') in calls and oe.dictModules['connman'].agent.answer is None and '12345678' not in ' '.join(LOG),
      '4: said on the screen; the password is held no longer, and is not in the log')
pages = through(wizard(s))
check(pages == ['system', 'netaccess', 'services', 'about'] and ('builtin', 'UpdateAddonRepos') in calls,
      f'4: the wizard without its page, and with what that page does when it is left ({pages})')
net = network(('wifi', 'Casa', psk, 40, 'online'))
s = wifi(net, *CASA)
check(net.asked == [] and s.skip == {'connman'}, '4: one that is connected already')
net = network()
s = wifi(net, *CASA, seen_after=3)
check(net.asked == ['/late'] and s.skip == {'connman'}, '4: one that is seen a little later')
net = network(('wifi', 'Otra', psk, 99, 'idle'))
s = wifi(net, *CASA)
check(net.asked == [] and s.said == 'NOT FOUND Casa' and not s.skip and state['clock'] <= hs.LOOK + 1 and there().get('wifi-key') == '12345678',
      f'4: one that is not there: said, after {state["clock"]} s, and its page is asked')
net = network(('wifi', 'Casa', psk, 40, 'idle'))
s = wifi(net, *CASA, connect=RuntimeError('org.freedesktop.DBus: net.connman.Error.InvalidArguments'))
check(s.said == 'REFUSED Casa' and not s.skip and state.get('clock', 0) <= 1, '4: one that does not take the password: said at once')
s = wifi(network(('wifi', 'Casa', psk, 40, 'idle')), *CASA, connect='failure')
check(s.said == 'REFUSED Casa', '4: one whose state says that it failed')
s = wifi(network(('wifi', 'Casa', psk, 40, 'idle')), *CASA, connect='association')
check(s.said == 'REFUSED Casa' and state['clock'] <= hs.JOIN + 1, f'4: one that never ends: not for ever ({state["clock"]} s)')
s = wifi(network(('wifi', 'Casa', psk, 40, 'idle')), *CASA, connect='association', cancel_at=2)
check(not s.said and not s.skip and state['clock'] <= 3, '4: the person does not wait: its page, with nothing said')
net = network(('wifi', 'Casa', psk, 40, 'idle'))
s = wifi(net, *CASA, connect=RuntimeError('org.freedesktop.DBus.Error.NoReply'))
check(s.said == 'REFUSED Casa' and state['clock'] >= hs.JOIN, '4: no answer of ConnMan in time: its state says how it went')
for name, sec, lines, asked, said in (
        ('an open one, answered as open', no, ('wifi-name=Casa',), ['/s0'], ''),
        ('an open one with that name where a password was written: not entered', no, CASA, [], 'REFUSED Casa'),
        ('one with a password where none was written: not entered', psk, ('wifi-name=Casa',), [], 'REFUSED Casa')):
    net = network(('wifi', 'Casa', sec, 40, 'idle'))
    s = wifi(net, *lines)
    check(net.asked == asked and s.said == said, f'4: {name} ({net.asked} {s.said})')
net = network(('wifi', 'CASA ', psk, 40, 'idle'))
s = wifi(net, *CASA)
check(net.asked == ['/s0'], '4: the same name but for its capitals and its spaces')
net = network(('wifi', 'CASA', psk, 40, 'idle'), ('wifi', 'casa', psk, 40, 'idle'))
s = wifi(net, *CASA)
check(net.asked == [] and s.said == 'NOT FOUND Casa', '4: ... not where two are')

# ---- 5. what ConnMan asks meanwhile (the agent of connman.py)
tree = ast.parse(open(os.path.join(LIB, 'modules', 'connman.py'), encoding='utf-8').read())


class Aborted(Exception):
    pass


class BaseAgent:
    def agent_abort(self):
        raise Aborted


class Keyboard:
    def __init__(self, *a):
        calls.append(('keyboard',) + a)

    def doModal(self):
        pass

    def isConfirmed(self):
        return True

    def getText(self):
        return 'typed'


env = {'dbus_connman': types.SimpleNamespace(Agent=BaseAgent), 'oe': oe, 'xbmc': types.SimpleNamespace(Keyboard=Keyboard),
       'ui_tools': types.SimpleNamespace(notification=lambda t, heading=None: calls.append(('note', t))), 'log': sys.modules['log']}
exec(compile(ast.Module([n for n in tree.body if isinstance(n, ast.ClassDef) and n.name == 'Agent'], []), 'connman.py', 'exec'), env)
fresh()
agent = env['Agent']()
agent.answer = ['/casa', '12345678']


def ask(path, fields={'Passphrase': {}}):
    try:
        return agent.request_input(path, fields)
    except Aborted:
        return 'aborted'


check(ask('/casa') == {'Passphrase': '12345678'} and ask('/casa') == 'aborted' and not calls, '5: the password once, then no: no keyboard')
agent.report_error('/casa', 'invalid-key')
check(not calls, '5: nothing is said on the screen of the one that is tried')
check(ask('/other') == {'Passphrase': 'typed'} and calls[0][0] == 'keyboard', '5: another network is asked as always')
agent.answer = ['/casa', None]
check(ask('/casa') == 'aborted', '5: a network answered as open that asks for a password: no')
agent.answer, calls[:] = None, []
check(ask('/casa') == {'Passphrase': 'typed'}, '5: once it is over, as always')
agent.report_error('/casa', 'invalid-key')
check(('note', oe._(35254)) in calls, '5: ... and so is an error')

# ---- 6. the wizard without answers, and its button Back
fresh()
pages = through(wizard(None))
check(pages == ['connman', 'system', 'netaccess', 'services', 'about'] and there() is None, f'6: no answers: every page ({pages})')

def back(w):
    try:
        w.onClick(1501)
    except ValueError as e:
        check(False, f'6: the button Back ({e})')

fresh()
w = wizard(None)
w.onClick(1500)
back(w)
check(state['text'] == '#34950' and through(w) == ['connman', 'connman', 'system', 'netaccess', 'services', 'about'],
      '6: Back on the first page after the welcome comes back to it')
fresh(slot('language=es_es', 'timezone=Europe/Madrid', 'name=salon'))
s = hs.Setup(FILE)
s.apply()
s.skip.add('connman')
w = wizard(s)
check([c for c in calls if c[0] == 'page'] == [('page', 'netaccess')], '6: with the first pages answered, it opens on the first question')
back(w)
check(state['text'] == '#34950' and [c for c in calls if c[0] == 'page'] == [('page', 'netaccess')], '6: Back comes to the welcome, which stays')
w.onClick(1500)
w.onClick(1500)
w.onClick(1501)
check([c[1] for c in calls if c[0] == 'page'] == ['netaccess', 'netaccess', 'services', 'netaccess'], '6: and one page back from the next one')

# ---- 7. service.py
text = open(os.path.join(ADDON, 'service.py'), encoding='utf-8').read()
tree = ast.parse(text)
names = ('installer_answers', 'forget_installer_answers', 'first_start', 'put_language')
env = {'oe': oe, 'log': sys.modules['log']}
exec(compile(ast.Module([n for n in tree.body if isinstance(n, ast.FunctionDef) and n.name in names], []), 'service.py', 'exec'), env)
sys.modules['hades_skin'] = types.SimpleNamespace(after_wizard=lambda: calls.append(('looks',)))
sys.modules['hades_language'] = types.SimpleNamespace(after_wizard=lambda: calls.append(('language',)))
oe.openWizard = lambda setup=None: calls.append(('wizard', setup))


class Fake:
    fail = False

    def apply(self):
        calls.append(('apply',))
        if Fake.fail:
            raise ValueError('x')


real = hs.Setup, hs.forget
hs.Setup, hs.forget = Fake, lambda: calls.append(('forget',))
fresh()
env['first_start']()
check([c[0] for c in calls] == ['apply', 'wizard', 'language', 'looks'] and isinstance(calls[1][1], Fake),
      '7: the answers, the wizard with them, its language, the looks')
fresh()
Fake.fail = True
env['first_start']()
check([c[0] for c in calls] == ['apply', 'wizard', 'language', 'looks'], '7: whatever goes wrong with them, the wizard opens')
fresh()
sys.modules['hades_language'].after_wizard = lambda: 1 / 0
env['first_start']()
check([c[0] for c in calls] == ['apply', 'wizard', 'looks'], '7: whatever goes wrong with the language, the looks come')
fresh()
oe.BOOT_STATUS = 'SAFE'
env['first_start']()
check([c[0] for c in calls] == ['wizard', 'looks'] and calls[0][1] is None, '7: not in the safe mode')
fresh()
env['forget_installer_answers']()
check(calls == [('forget',)], '7: with the wizard done, they are removed')
hs.Setup, hs.forget = real
run = re.search(r"if oe\.read_setting\('libreelec', 'wizard_completed'\) == None and not is_clean\(\):\n +threading\.Thread\(target=first_start\)"
                r"\.start\(\)\n +elif not is_clean\(\):\n +forget_installer_answers\(\)\n", text)
check(run is not None, '7: neither read nor removed in a clean start')

# ---- 8. its texts
po = open(os.path.join(ADDON, 'resources', 'language', 'resource.language.en_gb', 'strings.po'), encoding='utf-8').read()
texts = {n: re.search(rf'msgctxt "#{n}"\nmsgid "(.*)"\n', po) for n in range(34800, 34807)}
check(all(texts.values()) and [n for n, m in texts.items() if m[1].count('%s') == 1] == [34801, 34802, 34803], '8: its texts, with the name of the network')
shutil.rmtree(WORK, ignore_errors=True)
print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
