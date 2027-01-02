# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# Hades (3.1.1): what Hades changes in DBussy, which the settings add-on talks to the daemons with inside Kodi.
# - dbussy-9001: messages made in several threads at once, as with a page open while the daemons have things to say. Each
#   one stays what its thread made of it. Where two shared a wrapper, libdbus found one with no message and aborted the
#   process, which is Kodi.
# - dbussy-9002: a bus that goes. libdbus frees its watches as it reads the end of the connection, and nobody may ask them
#   for anything after that.
# usage: dbussy_test.py <folder with dbussy.py> <folder to work in> <seconds>
import asyncio
import os
import shutil
import subprocess
import sys
import threading
import time

LIB, WORK, SECONDS = os.path.abspath(sys.argv[1]), os.path.abspath(sys.argv[2]), float(sys.argv[3])
sys.path.insert(0, LIB)
import dbussy  # noqa: E402

THREADS = 4
CONF = '''<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig><type>session</type><listen>unix:path=%s/bus</listen><auth>EXTERNAL</auth>
<policy context="default"><allow send_destination="*" eavesdrop="true"/><allow eavesdrop="true"/><allow own="*"/></policy></busconfig>
'''
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text, flush=True)


def a_bus_that_goes():
    root = os.path.join(WORK, f'd{os.getpid()}')
    os.makedirs(root)
    with open(f'{root}/conf', 'w') as f:
        f.write(CONF % root)
    bus = subprocess.Popen(['dbus-daemon', f'--config-file={root}/conf', '--nofork', '--nopidfile'])
    try:
        end = time.monotonic() + 10
        while not os.path.exists(f'{root}/bus') and time.monotonic() < end:
            time.sleep(0.02)
        connection = dbussy.Connection.open(f'unix:path={root}/bus', private=True)
        asked, said = [], []
        real = dbussy.Watch.enabled
        dbussy.Watch.enabled = property(lambda self: (asked.append(1) if not connection.is_connected else None) or real.fget(self))

        async def until_it_goes():
            loop = asyncio.get_running_loop()
            loop.set_exception_handler(lambda loop, context: said.append(str(context.get('exception'))))
            connection.attach_asyncio(loop)
            await asyncio.sleep(0.2)
            bus.kill()
            for i in range(250):
                await asyncio.sleep(0.02)
                if not connection.is_connected:
                    break
            await asyncio.sleep(0.2)
        asyncio.run(until_it_goes())
        check(not connection.is_connected, 'the end of a bus is known')
        check(not asked and not said, f'and nothing that is gone with it is asked for anything ({len(asked)}) {said[:1]}')
        dbussy.Watch.enabled = real
    finally:
        bus.kill()
        bus.wait()
        shutil.rmtree(root, ignore_errors=True)


def messages():
    made, wrong = [], []

    def work(n):
        end = time.monotonic() + SECONDS
        count = 0
        while time.monotonic() < end and not wrong:
            message = dbussy.Message.new_signal(path=f'/of/thread{n}', iface='org.bluez.Device1', name='Changed')
            message.append_objects('s', f'{n}')
            if message.path != f'/of/thread{n}' or list(message.objects) != [f'{n}']:
                wrong.append(f'{message.path} {list(message.objects)} in the thread {n}')
            count += 1
        made.append(count)

    threads = [threading.Thread(target=work, args=(n,)) for n in range(THREADS)]
    for one in threads:
        one.start()
    for one in threads:
        one.join()
    check(len(made) == THREADS and min(made) > 100 and not wrong, f'each message is the one that its thread made {made} {wrong[:3]}')


a_bus_that_goes()
messages()
print('ALL PASSED' if not fails else f'FAILED: {fails}', flush=True)
sys.exit(1 if fails else 0)
