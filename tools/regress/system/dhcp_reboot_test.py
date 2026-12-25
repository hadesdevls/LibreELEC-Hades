#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The patch connman-9004: how soon a PC has its address when it asks for the one of the last time, against a server made
# here, each case on a cable of its own (run by dhcp_reboot_test.sh, in a network of its own):
#   released  the server knows nothing of that address, and is silent until it is asked for any (what a router does when
#             the address was released at the last stop): within 3 s, and not after the 5 s of a request
#   kept      the server says yes at once: no other question is asked
#   slow      the server says yes to it 2.5 s later: there is a lease all the same
#   refused   the server says no: it asks for any, 3 s later as always
#   deaf      nobody hears for 32 s (a switch that opens its port late): every question that connman asked before is
#             asked, at its time, and one more a second after the first
# usage: dhcp_reboot_test.py <program> [<case>...]       ends with an error when a check fails
import concurrent.futures as cf
import re
import socket
import struct
import subprocess
import sys
import time

LAST, OTHER, ROUTER = '10.9.0.20', '10.9.0.33', '10.9.0.1'
DISCOVER, OFFER, REQUEST, ACK, NAK = 1, 2, 3, 5, 6
ip = socket.inet_aton


def options(data):
    out, i = {}, 0
    while i < len(data) and data[i] != 255:
        if data[i]:
            out[data[i]] = data[i + 2:i + 2 + data[i + 1]]
            i += data[i + 1] + 1
        i += 1
    return out


def answer(sock, asked, mac, kind, address):
    boot = (struct.pack('!4B4sHH', 2, 1, 6, 0, asked[4:8], 0, 0) + ip('0.0.0.0') + ip(address if kind != NAK else '0.0.0.0')
            + ip(ROUTER) + ip('0.0.0.0') + mac + bytes(10 + 192) + b'\x63\x82\x53\x63' + bytes((53, 1, kind, 54, 4)) + ip(ROUTER)
            + bytes((51, 4)) + struct.pack('!I', 3600) + bytes((1, 4)) + ip('255.255.255.0') + b'\xff')
    udp = struct.pack('!4H', 67, 68, 8 + len(boot), 0) + boot
    head = struct.pack('!BBHHHBBH', 0x45, 0, 20 + len(udp), 0, 0, 64, 17, 0) + ip(ROUTER) + ip('255.255.255.255')
    s = sum(struct.unpack('!10H', head))
    s = (s & 0xffff) + (s >> 16)
    head = head[:10] + struct.pack('!H', ~(s + (s >> 16)) & 0xffff) + head[12:]
    sock.send(b'\xff' * 6 + sock.getsockname()[4] + b'\x08\x00' + head + udp)


def run(program, case, n):
    """The questions, [(ms, 'last' | 'any' | 'taken')], and what the client had"""
    near, far = f'near{n}', f'far{n}'
    for line in (f'link add {near} type veth peer name {far}', f'link set {near} up', f'link set {far} up'):
        subprocess.run(['ip', *line.split()], check=True)
    sock = socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x0800))
    sock.bind((far, 0x0800))
    sock.settimeout(.05)
    time.sleep(.3)
    client = subprocess.Popen([program, near, LAST], stdout=subprocess.PIPE, text=True)
    asked, first, later = [], None, []
    while client.poll() is None:
        now = time.monotonic()
        for one in [x for x in later if x[0] <= now]:
            later.remove(one)
            answer(sock, *one[1:])
        try:
            data = sock.recv(2048)
        except TimeoutError:
            continue
        boot = data[42:]
        if data[23] != 17 or data[36:38] != b'\x00\x43' or boot[236:240] != b'\x63\x82\x53\x63' or boot[0] != 1:
            continue
        now, had = time.monotonic(), options(boot[240:])
        first = first or now
        kind, mac = had[53][0], boot[28:34]
        what = 'any' if kind == DISCOVER else 'taken' if 54 in had else 'last'
        asked.append((round((now - first) * 1000), what))
        if case == 'deaf' and now - first < 32:
            continue
        if what == 'any':
            answer(sock, boot, mac, OFFER, OTHER)
        elif what == 'taken':
            answer(sock, boot, mac, ACK, OTHER)
        elif case == 'kept':
            answer(sock, boot, mac, ACK, LAST)
        elif case == 'slow':
            later.append((now + 2.5, boot, mac, ACK, LAST))
        elif case == 'refused':
            answer(sock, boot, mac, NAK, LAST)
    return asked, client.stdout.read().split()


def near(asked, *times):
    """Asked at those moments, and no more (each up to 1.2 s late: the clock of the client counts whole seconds)"""
    return len(asked) == len(times) and all(t - 100 <= a <= t + 1200 for (a, _), t in zip(asked, times))


CASES = {
    'released': lambda q, had, ms: had == OTHER and ms < 3000 and [w for _, w in q] == ['last', 'any', 'taken'],
    'kept': lambda q, had, ms: had == LAST and ms < 1000 and [w for _, w in q] == ['last'],
    'slow': lambda q, had, ms: had in (LAST, OTHER) and ms < 3500,
    'refused': lambda q, had, ms: had == OTHER and ms < 5000 and [w for _, w in q] == ['last', 'any', 'taken'],
    'deaf': lambda q, had, ms: had == '-' and near(q, 0, 1000, 5000, 10000, 15000, 20000, 25000, 30000) and 34000 < ms < 38000,
}
wanted = sys.argv[2:] or list(CASES)
failed = 0
with cf.ThreadPoolExecutor() as pool:
    runs = {case: pool.submit(run, sys.argv[1], case, n) for n, case in enumerate(wanted)}
    for case, one in runs.items():
        asked, out = one.result()
        good = len(out) == 3 and CASES[case](asked, out[1], int(out[2]))
        failed += not good
        print(f'{"ok" if good else "FAIL"}: {case}: {" ".join(out)} ms, asked {" ".join(f"{w}@{ms}" for ms, w in asked)}')
print(f'{"FAILED" if failed else "PASSED"}: {failed} failed of {len(wanted)} checks')
sys.exit(1 if failed else 0)
