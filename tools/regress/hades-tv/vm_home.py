# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Inside the virtual machine: a home with a television of each brand (televisions.py), and something with an address of the
# Internet. It says "ready" when all of them are there, and stays; what one of them shows on its screen is in /run/shown.
import fcntl
import os
import struct
import subprocess
import threading
import time

import televisions as T

HERE = os.path.dirname(os.path.abspath(__file__))
# (the kernel has no other network device built in; it is up while this program has it open)
tap = open('/dev/net/tun', 'r+b', buffering=0)
fcntl.ioctl(tap, 0x400454ca, struct.pack('16sH22x', b'home', 0x1002))  # TUNSETIFF, IFF_TAP | IFF_NO_PI
threading.Thread(target=lambda: [tap.read(65536) for _ in iter(int, 1)], daemon=True).start()
for line in ['link set lo up', 'link set home up multicast on', 'addr add 192.168.77.1/24 brd 192.168.77.255 dev home',
             'route add 224.0.0.0/4 dev home', 'addr add 203.0.113.5/24 dev home'] + ['addr add 192.168.77.%d/24 dev home' % n for n in range(10, 17)]:
    subprocess.run(['ip'] + line.split(), check=True)
there = {brand: made('192.168.77.%d' % n, HERE) for n, (brand, made) in enumerate(T.ALL.items(), 10)}
T.AnnouncesGoogle('192.168.77.15', 'Living room TV', '11:22:33:44:55:66')
for address in ('192.168.77.16', '203.0.113.5', '127.0.0.1'):
    T.Server(address, 7777, lambda one: one.sendall(b'here\n'))
# (one that takes it and says nothing)
T.Server('192.168.77.16', 3001, T.until_gone)
print('ready', flush=True)
shown = None
while True:
    if there['google'].shown != shown:
        shown = there['google'].shown
        with open('/run/shown.new', 'w') as f:
            f.write(shown or '')
        os.rename('/run/shown.new', '/run/shown')
    time.sleep(0.05)
