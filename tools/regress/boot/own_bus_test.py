# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# Hades (3.1.1): the LibreELEC settings add-on when Kodi changes of profile (LibreELEC-settings-9999-22). Kodi is one
# process that ends its services and starts them again, each time in a new interpreter of Python in itself. Here the same:
# two interpreters, one after the other, in a process with the real service.py, dbus_utils.py and agents of the add-on over
# the real DBussy and libdbus, a bus of its own, and a daemon on it with the methods of BlueZ and ConnMan that the agents
# need. In both lives the daemon reaches the agents and the signals arrive; each one ends at once, with a call that nobody
# answers and with a question on the screen; and nothing of the first is left for the second. And a bus that goes takes nothing with it.
# usage: own_bus_test.py <the add-on: its folder with service.py> <folder to work in> <folder with dbussy.py and ravel.py>
import json
import os
import shutil
import signal
import subprocess
import sys
import threading
import time

ADDON, WORK, LIB = (os.path.abspath(a) for a in sys.argv[1:4])
# (the address of a bus and of a socket are short)
ROOT = os.path.join(WORK, f'b{os.getpid()}')

CALLS = 400
LIFE = f'CALLS = {CALLS}\n' + r'''
import json, os, sys, threading, time, types
sys.path[:0] = [LIB, ADDON, ADDON + '/resources/lib']

def say(what, **more):
    with open(f'{ROOT}/events', 'a') as f:
        f.write(json.dumps({'life': N, 'what': what, **more}) + '\n')

def module(name, **has):
    sys.modules[name] = types.ModuleType(name)
    sys.modules[name].__dict__.update(has)
    return sys.modules[name]

closed = threading.Event()

class KodiMonitor:
    def abortRequested(self):
        return os.path.exists(f'{ROOT}/abort-{N}')
    def waitForAbort(self, seconds):
        until = time.monotonic() + seconds
        while time.monotonic() < until and not self.abortRequested():
            time.sleep(0.02)
        return self.abortRequested()

def builtin(what, wait=False):
    say('builtin', text=what)
    if what.startswith('Dialog.Close(yesnodialog'):
        closed.set()

def log(text, level=0):
    if level >= 3:
        say('error', text=text[:300])

module('xbmc', Monitor=KodiMonitor, executebuiltin=builtin, log=log, getInfoLabel=lambda w: '',
       getCondVisibility=lambda w: False, getGlobalIdleTime=lambda: 0)
module('syspath')
module('hades_find', tell=lambda: None)
module('hades_setup', forget=lambda: None)

import dbus_utils, dbus_bluez, dbus_connman, dbussy

def watched(name):
    """asyncio lets its own thread only tell a loop what to wait for"""
    real = getattr(dbus_utils.LOOP, name)
    def tell(*args, **kwargs):
        if dbus_utils.LOOP.is_running() and threading.current_thread() is not dbus_utils.LOOP_THREAD:
            say('touched', by=name)
        return real(*args, **kwargs)
    setattr(dbus_utils.LOOP, name, tell)
for name in ('add_reader', 'remove_reader', 'add_writer', 'remove_writer', 'call_later', 'call_at'):
    watched(name)

class Devices(dbus_bluez.Agent):
    def request_confirmation(self, device, passkey):
        if passkey == 0:
            say('asking')
            say('closed' if closed.wait(20) else 'left open')
            self.reject('closed')
        say('confirmed', passkey=int(passkey))

class Networks(dbus_connman.Agent):
    def request_input(self, path, fields):
        return {'Passphrase': f'of life {N}'}

class Seen(dbus_bluez.Listener):
    def on_interfaces_added(self, *a): pass
    def on_interfaces_removed(self, *a): pass
    def on_properties_changed(self, interface, changed, invalidated, path):
        say('signal', path=path)
    def on_device_disconnected(self, *a): pass

def call(name, limit=None):
    """a call to what never answers"""
    def run():
        before = getattr(dbus_utils, 'LIMIT', None)
        if limit:
            dbus_utils.LIMIT = limit
        begin = time.monotonic()
        try:
            dbus_utils.run_method('org.bluez', '/org/bluez/slow', 'org.bluez.Slow', name)
            say(name, error='none')
        except Exception as e:
            say(name, error=type(e).__name__, text=str(e), seconds=time.monotonic() - begin)
        if limit:
            dbus_utils.LIMIT = before
    threading.Thread(target=run).start()

def wait_for_it():
    """and one that its thread waits for by itself, as that of a page"""
    try:
        dbus_utils.call_method('org.bluez', '/org/bluez/slow', 'org.bluez.Slow', 'NeverToo')
        say('NeverToo', error='none')
    except Exception as e:
        say('NeverToo', error=type(e).__name__, text=str(e))
page = threading.Thread(target=wait_for_it)

def load_modules():
    oe.kept = [Devices(), Networks(), Seen()]
    say('loaded', quick=dbus_utils.run_method('org.bluez', '/org/bluez/slow', 'org.bluez.Slow', 'Quick'))
    if N == 1:
        call('Limited', limit=1)

def stop_service():
    for agent in oe.kept[:2]:
        agent.unregister_agent()
    say('stop_service')
    if N == 2:
        page.join()
    raise RuntimeError('a module that fails as it ends')

oe = module('oe', BOOT_STATUS='NORMAL', winOeMain=None, dictModules={}, read_setting=lambda *a: 'True' if 'wizard_completed' in a else None,
            load_modules=load_modules, start_service=lambda: say('started'), stop_service=stop_service,
            release=lambda: say('released'), standby_devices=lambda: None)
import service
service.Service_Thread.SOCKET = f'{ROOT}/s{N}'

def pending():
    while not os.path.exists(f'{ROOT}/pend-{N}'):
        if os.path.exists(f'{ROOT}/abort-{N}'):
            return
        time.sleep(0.02)
    call('Never')
    page.start()
threading.Thread(target=pending).start()

def busy():
    """calls from another thread, one after the other, as a page that is open makes them"""
    while not os.path.exists(f'{ROOT}/busy'):
        time.sleep(0.02)
    wrong, begin = [], time.monotonic()
    for i in range(CALLS):
        try:
            if dbus_utils.call_method('org.bluez', '/org/bluez/slow', 'org.bluez.Slow', 'Quick') != 'here':
                wrong.append('another answer')
        except Exception as e:
            wrong.append(repr(e))
    say('busy', wrong=wrong[:3], seconds=time.monotonic() - begin)
def meanwhile():
    """what the loop does for another thread takes a moment, and then asks the bus for something"""
    while not os.path.exists(f'{ROOT}/meanwhile'):
        time.sleep(0.02)
    def slow(name):
        say('meanwhile')
        time.sleep(1)
        dbus_utils.BUS.request_name(name, flags=dbussy.DBUS.NAME_FLAG_DO_NOT_QUEUE)
    dbus_utils.on_loop(slow, name='org.bluez')
if N == 1:
    threading.Thread(target=busy).start()
    threading.Thread(target=meanwhile).start()
service.Monitor().run()
say('ended')
try:
    dbus_utils.run_method('org.bluez', '/org/bluez/slow', 'org.bluez.Slow', 'Quick')
    say('after', error='none')
except Exception as e:
    say('after', error=type(e).__name__, text=str(e))
'''

KODI = r'''
import _interpreters, json, sys
ADDON, ROOT, LIB, life = sys.argv[1:5]
for n in (1, 2, 3):
    one = _interpreters.create('legacy')
    failed = _interpreters.run_string(one, life, shared={'ADDON': ADDON, 'ROOT': ROOT, 'LIB': LIB, 'N': n})
    _interpreters.destroy(one)
    with open(f'{ROOT}/events', 'a') as f:
        f.write(json.dumps({'life': n, 'what': 'gone', 'failed': str(failed and failed.formatted)}) + '\n')
'''

CONF = '''<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>system</type><listen>unix:path=%s/bus</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
'''

fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text, flush=True)


def until(seconds, is_so):
    end = time.monotonic() + seconds
    while not (now := is_so()) and time.monotonic() < end:
        time.sleep(0.02)
    return now


def events(life, what, **has):
    try:
        with open(f'{ROOT}/events') as f:
            all_of_them = [json.loads(line) for line in f if line.endswith('\n')]
    except FileNotFoundError:
        return []
    return [e for e in all_of_them if e['life'] == life and e['what'] == what and all(e.get(k) == v for k, v in has.items())]


os.makedirs(ROOT)
with open(f'{ROOT}/conf', 'w') as f:
    f.write(CONF % ROOT)
os.environ['DBUS_SYSTEM_BUS_ADDRESS'] = f'unix:path={ROOT}/bus'
bus = subprocess.Popen(['dbus-daemon', f'--config-file={ROOT}/conf', '--nofork', '--nopidfile'])
until(10, lambda: os.path.exists(f'{ROOT}/bus'))
sys.path.insert(0, LIB)
import asyncio  # noqa: E402
import dbussy  # noqa: E402
import ravel  # noqa: E402
from dbussy import DBUS  # noqa: E402

agents = {'org.bluez': {}, 'net.connman': {}}
unregistered = []
LOOP = asyncio.new_event_loop()


def manager(daemon, interface, signature, error):
    """the one of a daemon that the agents say to that they are there: one for each connection"""
    def register(message, **more):
        if message.sender in agents[daemon]:
            raise ravel.ErrorReturn(error, 'Already Exists')
        agents[daemon][message.sender] = more['path']
    async def unregister(self, path, message):
        if manager.hung:
            await never()
        unregistered.append(message.sender)
        del agents[daemon][message.sender]
    keys = ['path', 'capability'][:len(signature)]
    return ravel.interface(ravel.INTERFACE.SERVER, name=interface)(type('Manager', (), {'RegisterAgent': ravel.method(
        name='RegisterAgent', in_signature=signature, out_signature='', arg_keys=keys, message_keyword='message')(
            (lambda self, path, message: register(message, path=path)) if len(keys) == 1 else
            (lambda self, path, capability, message: register(message, path=path))),
        'UnregisterAgent': ravel.method(name='UnregisterAgent', in_signature='o', out_signature='', arg_keys=['path'],
                                        message_keyword='message')(unregister)}))


manager.hung = False


async def never():
    await asyncio.sleep(3600)


@ravel.interface(ravel.INTERFACE.SERVER, name='org.bluez.Slow')
class Slow:
    @ravel.method(name='Quick', in_signature='', out_signature='s', result_keyword='reply')
    def quick(self, reply):
        reply[0] = 'here'

    @ravel.method(name='Limited', in_signature='', out_signature='')
    async def limited(self):
        await never()

    @ravel.method(name='Never', in_signature='', out_signature='')
    async def never(self):
        never.asked.add('Never')
        await never()

    @ravel.method(name='NeverToo', in_signature='', out_signature='')
    async def never_too(self):
        never.asked.add('NeverToo')
        await never()


@ravel.signal(name='NameOwnerChanged', in_signature='sss', arg_keys=('name', 'old', 'new'))
def gone(name, old, new):
    if not new:
        for of in agents.values():
            of.pop(name, None)


def connect():
    c = dbussy.Connection.bus_get(DBUS.BUS_SYSTEM, private=True)
    c.set_exit_on_disconnect(False)
    return c


daemons = []
for name, path, interface, signature in (('org.bluez', '/org/bluez', 'org.bluez.AgentManager1', 'os'),
                                         ('net.connman', '/', 'net.connman.Manager', 'o')):
    daemon = ravel.Connection(connect(), False).register_additional_standard()
    daemon.attach_asyncio(LOOP)
    daemon.request_name(name, flags=DBUS.NAME_FLAG_DO_NOT_QUEUE)
    daemon.register(path, False, manager(name, interface, signature, f'{name}.Error.AlreadyExists')())
    if name == 'org.bluez':
        daemon.register('/org/bluez/slow', False, Slow())
        daemon.listen_signal(interface=DBUS.INTERFACE_DBUS, fallback=True, func=gone, path='/', name='NameOwnerChanged')
    daemons.append(daemon)
threading.Thread(target=LOOP.run_forever, daemon=True).start()


async def again(daemon, name):
    """a daemon that ends and begins again, as Bluetooth turned off and on"""
    daemon.release_name(name)
    agents[name].clear()
    daemon.request_name(name, flags=DBUS.NAME_FLAG_DO_NOT_QUEUE)
    while daemon.connection.dispatch() == DBUS.DISPATCH_DATA_REMAINS:
        pass
asker = connect()


def ask(name, to, path, interface, method, *args, signature='', seconds=5):
    """what an agent answers to its daemon, or the name of the error"""
    message = dbussy.Message.new_method_call(destination=to, path=path, iface=interface, method=method)
    message.append_objects(signature, *args)
    try:
        return list(asker.send_with_reply_and_block(message, seconds).expect_return_objects(''.join(name)))
    except dbussy.DBusError as e:
        return e.name


def confirm(to, passkey, seconds=5):
    return ask('', to, agents['org.bluez'].get(to, '/kodi/agent/bluez'), 'org.bluez.Agent1', 'RequestConfirmation', '/org/bluez/hci0/dev',
               passkey, signature='ou', seconds=seconds)


def signal_of(path):
    message = dbussy.Message.new_signal(path=path, iface=DBUS.INTERFACE_PROPERTIES, name='PropertiesChanged')
    message.append_objects('sa{sv}as', 'org.bluez.Device1', {'Connected': ('b', True)}, [])
    asker.send(message)
    asker.flush()


with open(f'{ROOT}/err', 'w') as err:
    kodi = subprocess.Popen([sys.executable, '-I', '-c', KODI, ADDON, ROOT, LIB, LIFE], stdout=err, stderr=err)
try:
    first = None
    for life, name in ((1, 'the first profile'), (2, 'another profile')):
        check(until(30, lambda: events(life, 'started')), f'{name}: these settings start')
        check(events(life, 'loaded', quick='here'), f'{name}: and a daemon answers them')
        who = [set(agents[d]) for d in ('org.bluez', 'net.connman')]
        check(who[0] == who[1] and len(who[0]) == 1 and who[0] != first,
              f'{name}: the two agents are registered, by a connection of these settings {who} {[e["text"] for e in events(life, "error")][:1]}')
        me = first = who[0] or {':0.0'}
        me = next(iter(me))
        check(confirm(me, 1234) == [] and events(life, 'confirmed', passkey=1234), f'{name}: a device that asks for a confirmation is answered')
        said = ask('a{sv}', me, '/kodi/agent/connman', 'net.connman.Agent', 'RequestInput', '/net/connman/service/x',
                   {'Passphrase': ('a{sv}', {})}, signature='oa{sv}')
        check(f'of life {life}' in str(said), f'{name}: and a network that asks for its password {said}')
        signal_of(f'/org/bluez/hci0/dev{life}')
        check(until(5, lambda: events(life, 'signal', path=f'/org/bluez/hci0/dev{life}')), f'{name}: what the daemon tells is heard')
        if life == 1:
            limited = until(8, lambda: events(1, 'Limited'))
            check(limited and limited[0].get('seconds', 99) < 10 and limited[0]['error'] == 'DBusError' and
                  'Did not receive a reply' in limited[0]['text'], f'a call that is never answered ends, as the library says it {limited}')

            asyncio.run_coroutine_threadsafe(again(daemons[1], 'net.connman'), LOOP).result(5)
            check(until(5, lambda: set(agents['net.connman']) == who[1]), f'a daemon that begins again has its agent again {agents["net.connman"]}')

            # (nothing else comes after it, which would bring it along)
            open(f'{ROOT}/meanwhile', 'w').close()
            until(5, lambda: events(1, 'meanwhile'))
            signal_of('/org/bluez/hci0/meanwhile')
            check(until(3, lambda: events(1, 'signal', path='/org/bluez/hci0/meanwhile')), 'what comes while the loop waits for the bus is heard')

            # calls of a page while the daemon has things to say: nothing of it is lost, nor comes only with the next thing
            open(f'{ROOT}/busy', 'w').close()
            for i in range(CALLS):
                signal_of(f'/org/bluez/hci0/busy{i}')
                time.sleep(0.002)
            done = until(60, lambda: events(1, 'busy'))
            check(done and not done[0]['wrong'], f'the calls of a page while a daemon speaks are answered {done}')
            until(3, lambda: len(events(1, 'signal')) > CALLS + 1)
            heard = len(events(1, 'signal')) - 2
            check(heard == CALLS, f'and all of what it says is heard ({heard} of {CALLS})')
            check(confirm(me, 77) == [], 'and it is still reached')

        # the profile changes, with a call that nobody answers and a question on the screen
        never.asked = set()
        manager.hung = life == 2
        open(f'{ROOT}/pend-{life}', 'w').close()
        until(10, lambda: len(never.asked) == 2)
        answered = []
        on_screen = threading.Thread(target=lambda: answered.append(confirm(me, 0, 30)))
        on_screen.start()
        until(5, lambda: events(life, 'asking'))
        begin = time.monotonic()
        open(f'{ROOT}/abort-{life}', 'w').close()
        # (Kodi waits five seconds. The second time no daemon answers any more, and its end waits for a page that waits for one)
        check(until(1.5 if life == 1 else 4.5, lambda: events(life, 'gone')), f'{name}: it ends at once')
        print(f'      ({time.monotonic() - begin:.2f} s)', flush=True)
        if not until(35, lambda: events(life, 'gone') or kodi.poll() is not None):
            check(False, f'{name}: it does not end at all, and no other one can begin')
            break
        check(events(life, 'gone', failed='None'), f'{name}: without an error {[e["failed"] for e in events(life, "gone")]}')
        check(events(life, 'closed'), f'{name}: the question goes from the screen')
        on_screen.join(35)
        check(answered and isinstance(answered[0], str) and answered[0] != DBUS.ERROR_TIMEOUT, f'{name}: and the device knows that there is no answer {answered}')
        for call in ('Never', 'NeverToo'):
            check([e['error'] for e in events(life, call)] == ['DBusError'], f'{name}: who waited for the call is told {events(life, call)}')
        check(unregistered == ([me] * 2 if life == 1 else []), f'{name}: the daemons are told that the agents go, where they answer {unregistered}')
        unregistered.clear()
        check(events(life, 'released'), f'{name}: a module that fails as it ends does not leave the rest as it is')
        after = events(life, 'after')
        check(after and after[0]['error'] == 'DBusError', f'{name}: nothing more can be asked for after it {after}')
        check(until(5, lambda: not agents['org.bluez'] and not agents['net.connman']), f'{name}: no agent of it is left in the daemons')
        # (what the daemons go on saying, with nobody there)
        signal_of('/org/bluez/hci0/dev_nobody')
        confirm(me, 99, 1)
    else:
        # the system stops, and its bus before Kodi
        until(30, lambda: events(3, 'started'))
        bus.kill()
        bus.wait()
        time.sleep(0.5)
        check(kodi.poll() is None, 'without a bus Kodi goes on')
        open(f'{ROOT}/abort-3', 'w').close()
        until(20, lambda: kodi.poll() is not None)
    check(kodi.poll() == 0, f'Kodi goes on ({kodi.poll()})')
    said = open(f'{ROOT}/err').read().strip()
    check(not said, f'and nothing of what has ended complains {said[:900]}')
    touched = [e['by'] for n in (1, 2, 3) for e in events(n, 'touched')]
    check(not touched, f'only the thread of the loop tells it what to wait for {len(touched)} {sorted(set(touched))}')
finally:
    for one in (kodi, bus):
        if one.poll() is None:
            one.send_signal(signal.SIGKILL)
            one.wait()
    shutil.rmtree(ROOT, ignore_errors=True)
print('ALL PASSED' if not fails else f'FAILED: {fails}', flush=True)
os._exit(1 if fails else 0)
