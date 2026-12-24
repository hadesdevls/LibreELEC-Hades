# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The porter of the page for a phone (packages/mediacenter/hades-web/sources/hades-web.c) in a network of its own
# (unshare -rn), between Kodi's service (phone_stand_in) and phones: who is answered and who is not, what is served, a
# phone through it from the code to an order, who listens and goes away, the limits, and how it ends.
# In the network: web0 is a network card (192.168.77.1/24, by the name that the test build takes for one), box0 what a
# container has (10.55.0.1/24), and the phones are 192.168.77.x.
# Usage: porter_test.py <hades-web, test build> <phone_stand_in> <page folder> <work folder> [strace]
import http.client
import os
import signal
import socket
import struct
import subprocess
import sys
import time

import phone as P
from phone import Http, Kodi, Phone, Refused

porter, stand_in, page, work = sys.argv[1:5]
HOME, PORT = '192.168.77.1', 8420
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)


def ip(*args):
    subprocess.run(('ip',) + args, check=True)


ip('link', 'set', 'lo', 'up')
for name, address in (('web0', '192.168.77.1/24'), ('box0', '10.55.0.1/24')):
    ip('link', 'add', name, 'type', 'dummy')
    ip('addr', 'add', address, 'dev', name)
    ip('link', 'set', name, 'up')
for last in range(10, 20):
    ip('addr', 'add', '192.168.77.%d/32' % last, 'dev', 'lo')
ip('addr', 'add', '10.55.0.9/32', 'dev', 'lo')
ip('addr', 'add', '203.0.113.9/32', 'dev', 'lo')
NAME = 'hades-tv'

listening = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
listening.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
listening.bind(('0.0.0.0', PORT))
listening.listen(32)


class Porter:
    """The program, started as systemd starts it: the socket as descriptor 3"""

    def __init__(self, sock=None, env=None):
        code = ('import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; '
                'os.execv(sys.argv[1], sys.argv[1:])' % listening.fileno())
        self.log = open(os.path.join(work, 'porter.log'), 'ab')
        self.p = subprocess.Popen(['unshare', '-u', 'sh', '-c', 'hostname %s; exec "$@"' % NAME, 'sh', sys.executable, '-c', code,
                                   porter, sock or os.path.join(work, 'kodi.sock'), page],
                                  pass_fds=[listening.fileno()], stderr=self.log)

    def ended(self, seconds=5):
        try:
            return self.p.wait(seconds)
        except subprocess.TimeoutExpired:
            return None

    def pid(self):
        return self.p.pid


def ask(method='GET', path='/', headers=None, body=None, to=HOME, source='192.168.77.10', host=None, raw=False):
    """(status, headers, body); None: it closed the connection without an answer"""
    c = http.client.HTTPConnection(to, PORT, timeout=5, source_address=(source, 0))
    try:
        c.putrequest(method, path, skip_host=True, skip_accept_encoding=True)
        if host != '':
            c.putheader('Host', host or '%s:%d' % (to, PORT))
        for k, v in (headers or {}).items():
            c.putheader(k, v)
        if body is not None and 'Content-Length' not in (headers or {}):
            c.putheader('Content-Length', str(len(body)))
        c.endheaders(body)
        r = c.getresponse()
        return r.status, dict(r.getheaders()), r.read()
    except (http.client.BadStatusLine, ConnectionError, socket.timeout, OSError):
        return None
    finally:
        c.close()


def status(*args, **kw):
    r = ask(*args, **kw)
    return r and r[0]


# ------------------------------------------------------------------------------- without the player
p = Porter()
check(p.ended() == 1, 'end: without the player it does not serve')
kodi = Kodi(stand_in, os.path.join(work, 'kodi.sock'))
p = Porter()
time.sleep(0.3)
check(p.p.poll() is None, 'it runs')

# ------------------------------------------------------------------------------- what is served
FILES = {'/' + ('' if name == 'index.html' else name): name for name in os.listdir(page) if name != 'lang'}
FILES.update({'/lang/' + name: 'lang/' + name for name in os.listdir(os.path.join(page, 'lang'))})
check(len(FILES) > 8 and '/' in FILES and '/lang/en_gb.json' in FILES, 'served: the page is not whole: %s' % sorted(FILES))
for path, name in FILES.items():
    r = ask(path=path)
    check(r and r[0] == 200 and r[2] == open(os.path.join(page, name), 'rb').read(), 'served: ' + path)
    if not r:
        continue
    h = {k.lower(): v for k, v in r[1].items()}
    policy = h.get('content-security-policy', '')
    check("default-src 'none'" in policy and "frame-ancestors 'none'" in policy and 'unsafe' not in policy and '*' not in policy and
          h.get('x-content-type-options') == 'nosniff' and h.get('referrer-policy') == 'no-referrer' and
          h.get('cross-origin-resource-policy') == 'same-origin' and 'access-control-allow-origin' not in h, 'served: the headers of ' + path)
    again = ask(path=path, headers={'If-None-Match': h.get('etag', '')})
    check(again and again[0] == 304 and again[2] == b'', 'served: %s, that the browser has' % path)
    head = ask('HEAD', path)
    check(head and head[0] == 200 and head[2] == b'', 'served: HEAD of ' + path)
for path in ('/index.html', '/lang', '/lang/', '/lang/../page.js', '/../etc/passwd', '/..%2f..%2fetc%2fpasswd', '//etc/passwd', '/page.js/', '/storage/.kodi/userdata/passwords.xml', '/k', '/s',
             '/%00', '/page.js%00', '/jsonrpc', '/' + 'a' * 5000):
    s = status(path=path)
    check(s in (404, 414, 400, 431, None), 'served: %s: %s' % (path[:40], s))
for method in ('PUT', 'DELETE', 'OPTIONS', 'TRACE', 'CONNECT', 'PATCH', 'FOO'):
    check(status(method, '/') in (405, 400, 501, None), 'served: ' + method)

# ------------------------------------------------------------------------------- who is answered
for host in (HOME + ':8420', NAME + ':8420', NAME + '.local:8420', NAME.upper() + '.LOCAL:8420'):
    check(status(host=host) == 200, 'who: by ' + host)
for host in ('evil.example:8420', 'evil.example', '192.168.77.1.evil.example:8420', '192.168.77.10:8420', '10.55.0.1:8420', NAME + '.evil.example:8420',
             NAME + 'x:8420', HOME + ':80', HOME, NAME + '.localx:8420', '[::1]:8420', HOME + ':8420, evil.example', '', 'a' * 1000):
    check(status(host=host) in (421, 400, 431), 'who: by the name "%s": %s' % (host[:40], status(host=host)))
check(status(source='203.0.113.9') is None, 'who: an address that is not of the network')
check(status(to='10.55.0.1', source='10.55.0.9') is None, 'who: the network of a container')
check(status(to='10.55.0.1', source='192.168.77.10', host='10.55.0.1:8420') is None, 'who: through the address of another network')
check(status(to='127.0.0.1', source='127.0.0.1', host='127.0.0.1:8420') is None, 'who: from this system itself')

GOOD = {'Origin': 'http://%s:8420' % HOME, 'Content-Type': Http.KIND}
r = ask('POST', '/k', GOOD, b'\x01')
check(r and r[0] == 200 and r[2] == bytes([31, 4]), 'box: of this page')
check(status('POST', '/k', dict(GOOD, **{'Sec-Fetch-Site': 'same-origin'}), b'\x01') == 200, 'box: of this page, as browsers say it')
for what, h in (('without its origin', {'Content-Type': Http.KIND}), ('of another page', dict(GOOD, Origin='http://evil.example')),
                ('of no page', dict(GOOD, Origin='null')), ('with https', dict(GOOD, Origin='https://%s:8420' % HOME)),
                ('of another port', dict(GOOD, Origin='http://%s:80' % HOME)), ('of another site', dict(GOOD, **{'Sec-Fetch-Site': 'cross-site'})),
                ('of a form', dict(GOOD, **{'Content-Type': 'text/plain'})), ('without a type', {'Origin': GOOD['Origin']})):
    check(status('POST', '/k', h, b'\x01') == 403, 'box: ' + what)
check(status('POST', '/x', GOOD, b'\x01') == 404, 'box: to somewhere else')
check(status('POST', '/k', GOOD, b'\x05' * 4096) == 200, 'box: of 4096 bytes')
for size in (4097, 20000, 3000000):
    check(status('POST', '/k', GOOD, b'\x05' * size) in (413, None), 'box: of %d bytes' % size)
check(status('POST', '/k', dict(GOOD, **{'Content-Length': '99999999999999999999'}), b'\x01') in (400, 413, None), 'box: a length that is not one')
check(status() == 200, 'box: it goes on after all that')


# ------------------------------------------------------------------------------- a phone through it
class Way(Http):
    def __init__(self, source='192.168.77.10'):
        super().__init__(HOME, PORT)
        make = http.client.HTTPConnection
        self.make = lambda host, port, timeout: make(host, port, timeout=timeout, source_address=(source, 0))

    def call(self, box, seconds=5):
        P.http.client.HTTPConnection, keep = self.make, P.http.client.HTTPConnection
        try:
            return super().call(box, seconds)
        finally:
            P.http.client.HTTPConnection = keep

    def listen(self, box):
        P.http.client.HTTPConnection, keep = self.make, P.http.client.HTTPConnection
        try:
            return super().listen(box)
        finally:
            P.http.client.HTTPConnection = keep


def let_in(name, level, source='192.168.77.10'):
    p = Phone(Way(source), name)
    p.meet(kodi.window())
    number = p.compare()
    said = kodi.expect('ask').split()
    check(said[1] == number, 'phone: the number')
    check(p.told() == {'asked': True}, 'phone: asked about')
    kodi.do('answer %s %d' % (said[0], level))
    check(p.wait_in() == level, 'phone: let in')
    p.hello()
    p.listen()
    check('me' in p.told(), 'phone: told')
    return p


ana = let_in('Ana', 2)
t = []
for i in range(20):
    t0 = time.monotonic()
    check(ana.order('up') == 'done', 'phone: an order')
    t.append(time.monotonic() - t0)
print('an order and its answer: %.1f ms (the middle one of 20)' % (sorted(t)[10] * 1000))
check(sorted(t)[10] < 0.05, 'phone: an order takes %.0f ms' % (sorted(t)[10] * 1000))
t0 = time.monotonic()
kodi.do('tell now 1 {"title":"Primera luz"}')
check(ana.told() == {'now': {'title': 'Primera luz'}} and time.monotonic() - t0 < 0.2, 'phone: told at once')
open(os.path.join(work, 'cover'), 'wb').write(os.urandom(60000))
kodi.do('cover ' + os.path.join(work, 'cover'))
check(ana.order('cover') == open(os.path.join(work, 'cover'), 'rb').read(), 'phone: a picture of 60 kB')
# one that asks to be let in and closes its page is not asked about any more
b = Phone(Way('192.168.77.11'), 'Bea')
b.meet(kodi.window())
b.compare()
kodi.expect('ask')
b.told()
t0 = time.monotonic()
b.stream.close()
check(kodi.expect('gone') is not None and time.monotonic() - t0 < 1, 'phone: one that goes away is not asked about, at once')
t0 = time.monotonic()
kodi.do('remove ' + ana.id.hex())
check(ana.told() == {'bye': 'removed'} and ana.told() is False and time.monotonic() - t0 < 1, 'phone: taken off, at once')

# ------------------------------------------------------------------------------- too many, and too slow
eva = let_in('Eva', 2, '192.168.77.12')
many = []
for i in range(12):
    s = socket.create_connection((HOME, PORT), 2, ('192.168.77.13', 0))
    s.sendall(b'GET / HTTP/1.1\r\nHost: ')
    many.append(s)
time.sleep(0.3)
check(status(source='192.168.77.13') is None, 'many: a ninth connection of an address')
check(eva.order('up') == 'done', 'many: another phone, meanwhile')
for last in (14, 15, 16, 17):
    for i in range(8):
        s = socket.create_connection((HOME, PORT), 2, ('192.168.77.%d' % last, 0))
        s.sendall(b'POST /k HTTP/1.1\r\n')
        many.append(s)
time.sleep(0.3)
kodi.do('tell now 1 {"title":"x"}')
check(eva.told() == {'now': {'title': 'x'}}, 'many: who listens goes on with all the connections taken')
end = time.monotonic() + 25
while status(source='192.168.77.18') != 200 and time.monotonic() < end:
    time.sleep(0.5)
check(time.monotonic() < end, 'many: those that say nothing are closed')
check(eva.order('up') == 'done', 'many: the phone after it')
for s in many:
    s.close()
# a browser that does not read what it is told
slow = Phone(Way('192.168.77.12'))
slow.own, slow.kodi = eva.own, eva.kodi
slow.hello()
slow.listen()
eva.told()
eva.stream.sock.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 4096)
for i in range(400):
    kodi.do('tell now 1 "%s"' % (str(i) * 20000)[:20000])
check(status() == 200, 'slow: a browser that does not read')

# ------------------------------------------------------------------------------- how it ends
with open('/proc/%d/status' % p.pid()) as f:
    about = dict(x.split(':', 1) for x in f.read().splitlines())
print('memory: %s; NoNewPrivs %s, Seccomp %s' % (about['VmRSS'].strip(), about['NoNewPrivs'].strip(), about['Seccomp'].strip()))
check(about['NoNewPrivs'].strip() == '1', 'confined: no new privileges')
if 'filter' in sys.argv[5:]:
    check(about['Seccomp'].strip() == '2', 'confined: the filter is not there')
check(p.p.poll() is None, 'end: it still runs')
ip('addr', 'add', '192.168.78.1/24', 'dev', 'web0')
check(p.ended() == 0, 'end: when an address comes')
p = Porter()
time.sleep(0.3)
check(status(to='192.168.78.1', source='192.168.78.1', host='192.168.78.1:8420') == 200, 'end: the next one knows it')
kodi.p.send_signal(signal.SIGKILL)
check(p.ended() == 0, 'end: when the player goes away')
os.unlink(os.path.join(work, 'kodi.sock'))
said = open(os.path.join(work, 'porter.log'), errors='replace').read()
check('Sanitizer' not in said and 'runtime error' not in said, 'a sanitizer: ' + said[-600:])
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
