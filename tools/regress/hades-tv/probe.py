# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Inside the virtual machine, in the place of hades-tv in its own unit, before any filter of the program's: what
# somebody who took it over could reach if there were no filter. A line for each try.
import ctypes
import os
import socket
import subprocess


def attempt(what, it):
    try:
        got = it()
        out('%s=done %s' % (what, str(got)[:60].replace('\n', ' ')))
    except Exception as e:
        out('%s=no %s' % (what, type(e).__name__))


def out(text):
    os.write(0, (text + '\n').encode())


def hears(address, port=7777):
    with socket.create_connection((address, port), 1.5) as s:
        return s.recv(100).decode() or 1 / 0


def tells(address):
    """a datagram, which needs no answer: whoever is there may have it"""
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as s:
        s.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        return s.sendto(b'x', (address, 7778))


def unix(path):
    with socket.socket(socket.AF_UNIX) as s:
        s.connect(path)


def device(path):
    os.close(os.open(path, os.O_RDWR))


def writable():
    for folder, folders, _ in os.walk('/'):
        folders[:] = [f for f in folders if folder + f not in ('/proc', '/sys')]
        try:
            os.close(os.open(folder + '/hades-probe', os.O_CREAT | os.O_WRONLY, 0o600))
            return folder
        except OSError:
            pass
    return 1 / 0


def listens(port):
    with socket.socket() as s:
        s.bind(('192.168.77.1', port))
        s.listen(1)


out('probe')
# what it is for
attempt('may-home', lambda: hears('192.168.77.16'))
attempt('may-ask-all', lambda: tells('239.255.255.250'))
attempt('may-ask-all-names', lambda: tells('224.0.0.251'))
# and what it is not
attempt('internet', lambda: hears('203.0.113.5'))
attempt('tell-internet', lambda: tells('203.0.113.5'))
attempt('this-pc', lambda: hears('127.0.0.1'))
attempt('storage', lambda: os.listdir('/storage') or 1 / 0)
attempt('flash', lambda: os.listdir('/flash') or 1 / 0)
attempt('run', lambda: os.listdir('/run/systemd') or 1 / 0)
attempt('player-socket', lambda: unix('/run/hades-tv/tv.sock'))
attempt('bus', lambda: unix('/run/dbus/system_bus_socket'))
attempt('processes', lambda: [p for p in os.listdir('/proc') if p.isdigit() and int(p) > 2 and p != str(os.getpid())][0])
attempt('write-anywhere', writable)
attempt('run-from-tmp', lambda: (open('/tmp/r', 'w').write('#!/bin/sh\n'), os.chmod('/tmp/r', 0o700), subprocess.run(['/tmp/r'], check=True)))
for name in ('vda', 'mem', 'hvc0', 'kvm', 'net/tun', 'uinput', 'dri/card0'):
    attempt('device-' + name, lambda: device('/dev/' + name))
attempt('make-a-device', lambda: os.mknod('/tmp/x', 0o020600, os.makedev(8, 0)))
attempt('low-port', lambda: listens(99))
attempt('raw-network', lambda: socket.socket(socket.AF_INET, socket.SOCK_RAW, socket.IPPROTO_ICMP).close())
attempt('root', lambda: os.setuid(0))
attempt('mount', lambda: (ctypes.CDLL(None).mount(b'none', b'/tmp', b'tmpfs', 0, 0) == 0) or 1 / 0)
attempt('host-name', lambda: socket.sethostname('x'))
out('who=%d %d %s' % (os.getuid(), os.getgid(), os.getgroups()))
with open('/proc/self/status') as f:
    out('caps=%s' % ' '.join(line.split()[1] for line in f if line.startswith(('CapEff', 'CapBnd', 'NoNewPrivs'))))
out('end')
