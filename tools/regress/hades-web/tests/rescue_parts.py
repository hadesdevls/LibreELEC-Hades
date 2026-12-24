# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# What the tests of who answers the phones while Kodi does not have between them (rescue_test.py, key_test.py): the system
# around it, in a folder: what the kernel and LibreELEC say, and who does what it asks for. The folder is the last argument
# of the test.
import os
import socket
import sys
import threading
import time

work = sys.argv[-1]
root = os.path.join(work, 'root')
checks = []


def check(good, what):
    checks.append(bool(good))
    if not good:
        print('FAIL: ' + what, flush=True)


def put(path, text, mode=0o644):
    path = root + path
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'wb') as f:
        f.write(text if isinstance(text, bytes) else text.encode())
    os.chmod(path, mode)


class System:
    """In the place of hades-rescue-do.socket, or of hades-key-do.socket: the words that come, and what each one is answered"""

    def __init__(self, path):
        path = root + path
        os.makedirs(os.path.dirname(path), exist_ok=True)
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
        self.s.bind(path)
        self.s.listen(8)
        self.path, self.words, self.says, self.wait = path, [], {}, 0
        threading.Thread(target=self.reads, daemon=True).start()

    def reads(self):
        while True:
            try:
                c, _ = self.s.accept()
            except OSError:
                return
            threading.Thread(target=self.one, args=(c,), daemon=True).start()

    def one(self, c):
        got = b''
        while not got.endswith(b'\n'):
            more = c.recv(1000)
            if not more:
                break
            got += more
        word = got.decode()
        self.words.append(word)
        time.sleep(self.wait)
        try:
            c.sendall(self.says.get(word, b'ok\n'))
        except OSError:
            pass
        c.close()

    def took(self):
        out, self.words[:] = list(self.words), []
        return out


def state(running=True, up=1000, started=None, failed_=None):
    put('/sys/fs/cgroup/system.slice/kodi.service/cgroup.events', 'populated %d\nfrozen 0\n' % running)
    put('/proc/uptime', '%d.55 100.00\n' % up)
    for name, value in (('start', started), ('count', failed_)):
        path = '/run/kodi-failed-notice/' + name
        if value is None:
            if os.path.exists(root + path):
                os.unlink(root + path)
        else:
            put(path, '%d\n' % value)


def edid(name):
    out = bytearray(b'\0\xff\xff\xff\xff\xff\xff\0' + bytes(120))
    out[54:72] = b'\0\0\0\xfc\0' + name.ljust(13)[:13]
    return bytes(out)


def output(name, status, enabled, dpms, data=b''):
    for what, value in (('status', status), ('enabled', enabled), ('dpms', dpms)):
        put('/sys/class/drm/%s/%s' % (name, what), value + '\n')
    put('/sys/class/drm/%s/edid' % name, data)


def news(p, name, wanted=lambda v: True, seconds=6):
    """What it is told of that section, once it is what is wanted"""
    end = time.monotonic() + seconds
    while not (name in p.state and wanted(p.state[name])) and time.monotonic() < end:
        if p.told(1) is False:
            break
    return p.state.get(name)


def ends():
    """How it went, as the last line and as the status"""
    failed = checks.count(False)
    print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, len(checks)))
    sys.exit(failed != 0)
