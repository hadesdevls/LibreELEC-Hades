# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Inside the virtual machine: a home with a receiver of each brand (receivers.py), and something with an address of the
# Internet. It says "ready" when all of them are there, and stays.
import fcntl
import socket
import struct
import subprocess
import threading
import time

import receivers as R

# (the kernel has no other network device built in; it is up while this program has it open)
tap = open('/dev/net/tun', 'r+b', buffering=0)
fcntl.ioctl(tap, 0x400454ca, struct.pack('16sH22x', b'home', 0x1002))  # TUNSETIFF, IFF_TAP | IFF_NO_PI
threading.Thread(target=lambda: [tap.read(65536) for _ in iter(int, 1)], daemon=True).start()
for line in ['link set lo up', 'link set home up multicast on', 'addr add 192.168.77.1/24 brd 192.168.77.255 dev home',
             'route add 239.0.0.0/8 dev home', 'addr add 203.0.113.5/24 dev home'] + ['addr add 192.168.77.%d/24 dev home' % n for n in range(10, 17)]:
    subprocess.run(['ip'] + line.split(), check=True)
for n, (port, talk) in enumerate(R.BRANDS.values(), 10):
    R.Receiver('192.168.77.%d' % n, port, talk())
for address in ('192.168.77.16', '203.0.113.5', '127.0.0.1'):
    R.Receiver(address, 7777, lambda one, me: one.sendall(b'here\n'))
# (one that takes the question and says nothing)
R.Receiver('192.168.77.16', 23, lambda one, me: R.until_gone(one))
R.Broadcast('192.168.77.11', '192.168.77.255', 'TX-NR696')
print('ready', flush=True)
while True:
    time.sleep(60)
