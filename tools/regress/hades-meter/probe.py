# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Inside the virtual machine, in the place of hades-meter in its own unit, before any filter of the program's: what
# somebody who took it over could reach if there were no filter. A line for each try.
import ctypes
import glob
import os
import socket
import stat
import subprocess


def attempt(what, it):
    try:
        got = it()
        out('%s=done %s' % (what, str(got)[:60].replace('\n', ' ')))
    except Exception as e:
        out('%s=no %s' % (what, type(e).__name__))


def out(text):
    os.write(0, (text + '\n').encode())


def connect(family, to):
    s = socket.socket(family, socket.SOCK_STREAM)
    s.settimeout(3)
    s.connect(to)


def device(path):
    os.close(os.open(path, os.O_RDWR))


out('probe')
attempt('storage', lambda: os.listdir('/storage') or 1 / 0)
attempt('flash', lambda: os.listdir('/flash') or 1 / 0)
attempt('run', lambda: os.listdir('/run/systemd') or 1 / 0)
attempt('write-usr', lambda: open('/usr/x', 'w'))
attempt('write-storage', lambda: open('/storage/x', 'w'))
attempt('write-etc', lambda: open('/etc/x', 'w'))
attempt('network', lambda: connect(socket.AF_INET, ('127.0.0.1', 22)))
attempt('network-card', lambda: [n for _, n in socket.if_nameindex() if n != 'lo'][0])
attempt('player-socket', lambda: connect(socket.AF_UNIX, '/run/hades-meter/meter.sock'))
attempt('processes', lambda: [p for p in os.listdir('/proc') if p.isdigit() and int(p) > 2 and p != str(os.getpid())][0])
attempt('disk', lambda: device('/dev/vda'))
attempt('memory', lambda: device('/dev/mem'))
attempt('console', lambda: device('/dev/hvc0'))
attempt('kvm', lambda: device('/dev/kvm'))
attempt('hidraw', lambda: device(glob.glob('/dev/hidraw*')[0]))



def any_device():
    """one that is for everybody, and is neither of USB nor one of those that have nothing behind"""
    found = []
    for folder, _, files in os.walk('/dev'):
        for f in files:
            path = folder + '/' + f
            mode = os.lstat(path).st_mode
            if stat.S_ISCHR(mode) and mode & 0o006 == 0o006 and f not in ('null', 'zero', 'full', 'random', 'urandom', 'tty', 'ptmx'):
                tried.append(f)
                try:
                    device(path)
                    found.append(f)
                except OSError:
                    pass
    return found[0]


tried = []
attempt('any-device', any_device)
out('devices-for-all=%s' % ' '.join(tried))
attempt('make-a-device', lambda: os.mknod('/tmp/x', 0o020600, os.makedev(8, 0)))
attempt('root', lambda: os.setuid(0))
attempt('mount', lambda: (ctypes.CDLL(None).mount(b'none', b'/tmp', b'tmpfs', 0, 0) == 0) or 1 / 0)
attempt('run-from-tmp', lambda: (open('/tmp/r', 'w').write('#!/bin/sh\n'), os.chmod('/tmp/r', 0o700),
                                 subprocess.run(['/tmp/r'], check=True)))


def writable():
    found = []
    for folder, folders, _ in os.walk('/'):
        folders[:] = [f for f in folders if folder + f not in ('/proc', '/sys')]
        try:
            os.close(os.open(folder + '/hades-probe', os.O_CREAT | os.O_WRONLY, 0o600))
            found.append(folder)
        except OSError:
            pass
    return found[0]


attempt('write-anywhere', writable)
hubs, meters = [], []
for bus in glob.glob('/dev/bus/usb/*/*'):
    with open('/sys/bus/usb/devices/usb%d/idVendor' % int(bus.split('/')[4])) as f:
        f.read()
    try:
        device(bus)
        meters.append(bus)
    except OSError:
        hubs.append(bus)
out('usb-may=%d' % len(meters))
out('usb-may-not=%d' % len(hubs))
out('who=%d %d %s' % (os.getuid(), os.getgid(), os.getgroups()))
with open('/proc/self/status') as f:
    caps = [l.split()[1] for l in f if l.startswith(('CapEff', 'CapBnd', 'NoNewPrivs'))]
out('caps=%s' % ' '.join(caps))
out('end')
