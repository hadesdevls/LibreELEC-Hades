# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The far side of page_test.mjs: Kodi's service (phone_stand_in) and the porter, in a network of their own (unshare
# -rn), for a browser that is somewhere else (the bench has none): the connections of the browser come in the standard
# input and go out in the standard output, so nothing listens in a real network. In packets, both ways: the number of
# the connection (with OTHER: it goes to the door of a phone with a key, that has a porter of its own) and the size (4
# bytes each, little endian) and what goes in it; size 0: it ended. Connection 0 is the lines of the test: "kodi <command
# of phone_stand_in>" (@NOW: the clock of the player in ms, and @IN9000 nine seconds later; @FAR: the folder of what
# follows), "porter off" and "porter on", "keyed on" (the porter of a phone with a key, in place of the other), "pack"
# (each file of the page packed beside it, as the package does), and "file <name> <base64>", a file of the page or the
# picture of what plays, in a folder of this run; and what phone_stand_in says back.
# usage: unshare -rn python3 far.py <folder with phone_stand_in, hades-web and page/>
import base64
import gzip
import os
import re
import shutil
import socket
import struct
import subprocess
import sys
import tempfile
import threading
import time

folder = sys.argv[1]
HOME, PHONE, PORT, KEYED, NAME = '192.168.77.1', '192.168.77.10', 8420, 8421, 'hades-tv'
OTHER = 1 << 30
back, lock = sys.stdout.buffer, threading.Lock()


def ip(*args):
    subprocess.run(('ip',) + args, check=True)


def send(number, data):
    with lock:
        back.write(struct.pack('<II', number, len(data)) + data)
        back.flush()


mine = tempfile.mkdtemp(prefix='far-', dir=folder)
shutil.copytree(os.path.join(folder, 'page'), os.path.join(mine, 'page'))
ip('link', 'set', 'lo', 'up')
ip('link', 'add', 'web0', 'type', 'dummy')
ip('addr', 'add', HOME + '/24', 'dev', 'web0')
ip('link', 'set', 'web0', 'up')
ip('addr', 'add', PHONE + '/32', 'dev', 'lo')
doors = {}
for port in (PORT, KEYED):
    doors[port] = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
    doors[port].setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    doors[port].bind(('0.0.0.0', port))
    doors[port].listen(32)

path = os.path.join(mine, 'sock')
kodi = subprocess.Popen([os.path.join(folder, 'phone_stand_in'), path], stdin=subprocess.PIPE, stdout=subprocess.PIPE, text=True,
                        bufsize=1)
log = open(os.path.join(folder, 'porter.log'), 'ab')


def start(port):
    """The porter, as systemd starts it: the socket as descriptor 3. The one of a phone with a key does not look for the player"""
    listening = doors[port]
    code = ('import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; '
            'os.execv(sys.argv[1], sys.argv[1:])' % listening.fileno())
    return subprocess.Popen(['unshare', '-u', 'sh', '-c', 'hostname %s; exec "$@"' % NAME, 'sh', sys.executable, '-c', code,
                             os.path.join(folder, 'hades-web'), path if port == PORT else '!' + path, os.path.join(mine, 'page'),
                             path + '.no' if port == PORT else path],
                            pass_fds=[listening.fileno()], stderr=log)


def lines():
    for line in kodi.stdout:
        send(0, line.encode())
    send(0, b'gone\n')


threading.Thread(target=lines, daemon=True).start()
porters, wanted = {}, False


def again():
    """(it ends by itself when nobody comes, and systemd starts it for the next one)"""
    while True:
        time.sleep(0.1)
        for port, porter in list(porters.items()):
            if wanted and porters.get(port) is porter and porter.poll() is not None:
                porters[port] = start(port)


threading.Thread(target=again, daemon=True).start()
open_now = {}


def reads(number, s):
    while True:
        try:
            data = s.recv(65536)
        except OSError:
            data = b''
        if not data:
            break
        send(number, data)
    if open_now.pop(number, None):
        send(number, b'')
    s.close()


def take(n):
    data = b''
    while len(data) < n:
        more = sys.stdin.buffer.read1(n - len(data))
        if not more:
            return None
        data += more
    return data


while True:
    head = take(8)
    if head is None:
        break
    number, size = struct.unpack('<II', head)
    data = take(size) if size else b''
    if number == 0:
        line = data.decode()
        if line == 'porter off':
            wanted = False
            for porter in porters.values():
                porter.kill()
                porter.wait()
        elif line in ('porter on', 'keyed on'):
            # (the player that is behind them speaks with one at a time)
            for port in list(porters):
                porter = porters.pop(port)
                porter.kill()
                porter.wait()
            port = PORT if line == 'porter on' else KEYED
            porters[port] = start(port)
            wanted = True
        elif line == 'pack':
            for at, _, names in os.walk(os.path.join(mine, 'page')):
                for name in names:
                    with open(os.path.join(at, name), 'rb') as f, open(os.path.join(at, name + '.gz'), 'wb') as out:
                        out.write(gzip.compress(f.read(), 9, mtime=0))
        elif line.startswith('file '):
            _, name, body = line.split(' ')
            with open(os.path.join(mine, name), 'wb') as f:
                f.write(base64.b64decode(body))
        else:
            now = int(time.monotonic() * 1000)
            line = re.sub('@IN([0-9]+)', lambda later: str(now + int(later[1])), line[5:])
            kodi.stdin.write(line.replace('@NOW', str(now)).replace('@FAR', mine) + '\n')
        continue
    if not data:
        s = open_now.pop(number, None)
        if s:
            try:
                s.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass
        continue
    s = open_now.get(number)
    if not s:
        s = open_now[number] = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        s.bind((PHONE, 0))
        s.connect((HOME, KEYED if number & OTHER else PORT))
        threading.Thread(target=reads, args=(number, s), daemon=True).start()
    try:
        s.sendall(data)
    except OSError:
        pass
wanted = False
for porter in porters.values():
    porter.kill()
kodi.stdin.write('quit\n')
kodi.stdin.close()
kodi.wait(60)
shutil.rmtree(mine)
