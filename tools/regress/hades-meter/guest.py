# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Inside the virtual machine: does what vm_test.py says, one JSON line after another.
import json
import os
import socket
import subprocess
import sys

port = open('/dev/virtio-ports/hades.test' if os.path.exists('/dev/virtio-ports/hades.test') else sys.argv[1], 'r+b', buffering=0)
ends = {}


def answer(what):
    out = json.dumps(what).encode() + b'\n'
    while out:
        out = out[port.write(out) or 0:]


def line():
    out = b''
    while not out.endswith(b'\n'):
        out += port.read(1) or b''
    return json.loads(out)


def do(order):
    kind = order['do']
    if kind == 'run':
        r = subprocess.run(['/bin/sh', '-c', order['what']], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        return r.stdout.decode(errors='replace')
    if kind == 'connect':
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(70)
        s.connect(order.get('to', '/run/hades-meter/meter.sock'))
        ends[order['name']] = (s, s.makefile('rb'))
        return ''
    s, f = ends[order['name']]
    if kind == 'say':
        s.sendall(order['line'].encode() + b'\n')
        return ''
    if kind == 'hear':
        return f.readline().decode(errors='replace').rstrip('\n')
    if kind == 'close':
        f.close()
        s.close()
        del ends[order['name']]
        return ''
    raise ValueError(kind)


answer('ready')
while True:
    try:
        answer({'ok': do(line())})
    except Exception as e:  # said to the other end, which knows what to think of it
        answer({'failed': '%s: %s' % (type(e).__name__, e)})
