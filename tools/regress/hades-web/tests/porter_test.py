# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The porter of the page for a phone (packages/mediacenter/hades-web/sources/hades-web.c) in a network of its own
# (unshare -rn), between Kodi's service (phone_stand_in) and phones: who is answered and who is not, what is served, a
# phone through it from the code to an order, who listens and goes away, the limits, and how it ends.
# In the network: web0 is a network card (192.168.77.1/24, by the name that the test build takes for one), box0 what a
# container has (10.55.0.1/24), and the phones are 192.168.77.x.
# Usage: porter_test.py <hades-web, test build> <phone_stand_in> <page folder> <work folder> [strace]
import gzip
import http.client
import os
import select
import signal
import socket
import struct
import subprocess
import sys
import threading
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


def most_at_once(size):
    """What the kernel takes for a browser that does not read yet"""
    with open('/proc/sys/net/ipv4/tcp_wmem', 'w') as f:
        f.write('4096 16384 %d' % size)


most_at_once(16384) # (or it takes a whole file, and the porter does not wait for who reads it)
for name, address in (('web0', '192.168.77.1/24'), ('box0', '10.55.0.1/24')):
    ip('link', 'add', name, 'type', 'dummy')
    ip('addr', 'add', address, 'dev', name)
    ip('link', 'set', name, 'up')
for last in range(10, 23):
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
                                   porter, os.path.join(work, 'kodi.sock') if sock is None else sock, page, os.path.join(work, 'rescue.sock')],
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

# (from now on, while the rest goes on: those that send or take a letter now and then, for as long as they are let)
drips = {}


def held(address, port):
    """Whether the porter still has the connection of this one: once it closes it, the kernel's has no owner."""
    away = '%s:%04X' % (socket.inet_aton(address)[::-1].hex().upper(), port)
    with open('/proc/net/tcp') as f:
        lines = [line.split() for line in f][1:]
    return any(line[2] == away and line[9] != '0' for line in lines)


def dribble(what, last, first, more, least, most):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_RCVBUF, 2048)
    s.bind(('192.168.77.%d' % last, 0))
    s.connect((HOME, PORT))
    start = time.monotonic()
    try:
        s.sendall(first)
        while time.monotonic() - start < most + 15:
            time.sleep(1)
            if not held(*s.getsockname()):
                break
            if more:
                s.sendall(more)
            else:
                s.recv(1024)
    except OSError:
        pass
    drips[what] = (time.monotonic() - start, least, most)
    s.close()


to_us = b'Host: %s:%d\r\n' % (HOME.encode(), PORT)
dribbles = [threading.Thread(target=dribble, args=a) for a in (
    ('the headers', 20, b'GET / HTTP/1.1\r\n' + to_us + b'X: ', b'x', 30, 30),
    ('the body', 21, b'POST /k HTTP/1.1\r\n' + to_us + b'Origin: http://%s:%d\r\nContent-Type: %s\r\nContent-Length: 4000\r\n\r\n' % (
        HOME.encode(), PORT, Http.KIND.encode()), b'x', 30, 30),
    ('a file', 22, b'GET /jost.ttf HTTP/1.1\r\n' + to_us + b'\r\n', None, 60, 60))]
for t in dribbles:
    t.start()

# ------------------------------------------------------------------------------- what is served
FILES = {'/' + ('' if name == 'index.html' else name): name for name in os.listdir(page) if name != 'lang' and not name.endswith('.gz')}
FILES.update({'/lang/' + name: 'lang/' + name for name in os.listdir(os.path.join(page, 'lang')) if not name.endswith('.gz')})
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
    # packed, to who takes it that way: the same bytes once it is open, and another tag than the plain one
    small = ask(path=path, headers={'Accept-Encoding': 'gzip, deflate'})
    s = {k.lower(): v for k, v in small[1].items()} if small else {}
    check(small and small[0] == 200 and s.get('content-encoding') == 'gzip' and gzip.decompress(small[2]) == r[2] and
          s.get('content-type') == h.get('content-type') and s.get('etag') not in (None, h.get('etag')) and
          'content-encoding' not in h and h.get('vary') == s.get('vary') == 'Accept-Encoding', 'packed: ' + path)
    again = ask(path=path, headers={'Accept-Encoding': 'gzip', 'If-None-Match': s.get('etag', '')})
    check(again and again[0] == 304 and again[2] == b'', 'packed: %s, that the browser has' % path)
    check(status(path=path + '.gz') == 404, 'packed: it has no name of its own: ' + path)
# all of it through one connection, as a browser does: one for each file would be 25 times the way there and back
one = http.client.HTTPConnection(HOME, PORT, timeout=5, source_address=('192.168.77.10', 0))
one.connect()
through, same = one.sock, True
for path in list(FILES)[:12] + ['/k'] + list(FILES)[:3]:
    one.request('POST' if path == '/k' else 'GET', path, *((b'\x01', {'Origin': 'http://%s:%d' % (HOME, PORT), 'Content-Type': Http.KIND}) if path == '/k' else ()))
    r = one.getresponse()
    r.read()
    same = same and r.status == 200 and one.sock is through
check(same, 'one: every file through the same connection')
one.close()
for takes in ('', 'identity', 'gzip;q=0', 'deflate, gzip;q=0', 'x-gzip', 'br', 'gzipped'):
    r = ask(path='/page.js', headers={'Accept-Encoding': takes})
    check(r and r[0] == 200 and r[2] == open(os.path.join(page, 'page.js'), 'rb').read(), 'packed: not to who says "%s"' % takes)
for path in ('/index.html', '/lang', '/lang/', '/lang/../page.js', '/../etc/passwd', '/..%2f..%2fetc%2fpasswd', '//etc/passwd', '/page.js/', '/storage/.kodi/userdata/passwords.xml', '/k', '/s', '/a',
             '/%00', '/page.js%00', '/jsonrpc', '/' + 'a' * 5000):
    s = status(path=path)
    check(s in (404, 414, 400, 431, None), 'served: %s: %s' % (path[:40], s))
for method in ('PUT', 'DELETE', 'OPTIONS', 'TRACE', 'CONNECT', 'PATCH', 'FOO'):
    check(status(method, '/') in (405, 400, 501, None), 'served: ' + method)

# ------------------------------------------------------------------------------- who is answered
for host in (HOME + ':8420', NAME + ':8420', NAME + '.local:8420', NAME.upper() + '.LOCAL:8420', NAME + '-2.local:8420', NAME + '-14.local:8420'):
    check(status(host=host) == 200, 'who: by ' + host)
for host in ('evil.example:8420', 'evil.example', '192.168.77.1.evil.example:8420', '192.168.77.10:8420', '10.55.0.1:8420', NAME + '.evil.example:8420',
             NAME + 'x:8420', NAME + '-2:8420', NAME + '-.local:8420', NAME + '-x.local:8420', NAME + '-2x.local:8420', NAME + '-1234.local:8420', NAME + '-2-3.local:8420',
             NAME + '-2.evil.example:8420', NAME + '-2.local.evil.example:8420', HOME + ':8421', HOME + ':80', HOME, NAME + '.localx:8420', '[::1]:8420', HOME + ':8420, evil.example', '', 'a' * 1000):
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
check(status('POST', '/k', GOOD, b'\x05' * 40960) == 200, 'box: of 40 KB')
for size in (40961, 65536, 3000000):
    check(status('POST', '/k', GOOD, b'\x05' * size) in (413, None), 'box: of %d bytes' % size)
check(status('POST', '/k', dict(GOOD, **{'Content-Length': '99999999999999999999'}), b'\x01') in (400, 413, None), 'box: a length that is not one')
check(status() == 200, 'box: it goes on after all that')
# a line of home automation: of a program, never of a page
r = ask('POST', '/a', {'Content-Type': 'text/plain'}, b'some line')
check(r and r[0] == 200 and r[2] == b'no\n' and {k.lower(): v for k, v in r[1].items()}['content-type'].startswith('text/plain'), 'line: %s' % (r,))
check(status('POST', '/a', {}, b'x' * 256) == 200 and status('POST', '/a', {}, b'x' * 257) in (413, None), 'line: its length')
for h in ({'Origin': 'http://%s:8420' % HOME}, {'Origin': 'http://evil.example'}, {'Origin': 'null'}, {'Referer': 'http://evil.example/'},
          {'Sec-Fetch-Site': 'cross-site'}, {'Sec-Fetch-Mode': 'no-cors'}):
    check(status('POST', '/a', dict(h, **{'Content-Type': 'text/plain'}), b'some line') == 403, 'line: of a browser, with %s' % h)
check(status('POST', '/a', {}, b'some line', host='evil.example:8420') == 421 and status(path='/a') == 404, 'line: to somewhere else')
kodi.do('key lamps123 %s pause Lamps' % ('5a' * 32))
said = P.act('lamps123', b'\x5a' * 32, 'pause')
check(ask('POST', '/a', {}, said.encode()) and kodi.expect('order') == '16 1  2 done', 'line: of a key')
# (as somebody would send it from a shell, word by word as the page tells it)
line = subprocess.run(['sh', '-c', 'L="lamps123 $(date +%s) $(openssl rand -hex 8) pause"; printf "%s %s" "$L" '
                       '"$(printf %s "$L" | openssl dgst -sha256 -mac HMAC -macopt hexkey:' + '5a' * 32 + ' | sed "s/.* //")"'],
                      capture_output=True, text=True).stdout
r = ask('POST', '/a', {}, line.encode())
check(r and r[2] == b'done\n' and kodi.expect('order') == '16 1  2 done', 'line: made in a shell: %s %s' % (line, r))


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
# (a pulse that came while the test waited is no answer to what follows)
while ana.told(0.05) is not None:
    pass
t0 = time.monotonic()
kodi.do('remove ' + ana.id.hex())
check(ana.told() == {'bye': 'removed'} and ana.told() is False and time.monotonic() - t0 < 1, 'phone: taken off, at once')

# ------------------------------------------------------------------------------- too many, and too slow
eva = let_in('Eva', 2, '192.168.77.12')
many = []
# (what four browsers open at once has to go in: two windows of a phone, the phones behind a router of the house)
for i in range(24):
    s = socket.create_connection((HOME, PORT), 2, ('192.168.77.13', 0))
    s.sendall(b'GET / HTTP/1.1\r\nHost: ')
    many.append(s)
time.sleep(0.3)
check(all(not select.select([s], [], [], 0)[0] for s in many), 'many: 24 connections of an address')
check(status(source='192.168.77.13') is None, 'many: one more of that address')
check(eva.order('up') == 'done', 'many: another phone, meanwhile')
got = []
def whole(source):
    got.append(status(source=source))
crowd = [threading.Thread(target=whole, args=('192.168.77.14',)) for i in range(18)]
for t in crowd:
    t.start()
for t in crowd:
    t.join()
check(got == [200] * 18, 'many: three browsers at once of another address, meanwhile: %s' % got)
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
# a page that somebody leaves frees its connection at once, also while an older one of the same browser says nothing
older = http.client.HTTPConnection(HOME, PORT, timeout=5, source_address=('192.168.77.19', 0))
older.request('GET', '/', headers={'Host': '%s:%d' % (HOME, PORT)})
older.getresponse().read()
left, again = [], Phone(Way('192.168.77.19'))
again.own, again.kodi = eva.own, eva.kodi
try:
    again.hello()
    for i in range(40):
        again.listen()
        again.told()
        again.stream.sock.shutdown(socket.SHUT_WR)
        left.append(again.stream)
        time.sleep(0.02)
except (AssertionError, OSError, http.client.HTTPException) as e:
    print('left: %r' % e)
check(len(left) == 40, 'left: after %d pages that somebody left it lets nobody in' % len(left))
for s in left:
    s.c.close()  # (the porter closed its end long ago: there is nothing left to shut down)
older.close()


# a connection that brought a file and that nobody uses is let go soon, for there are six of them for each page; and one on
# which something else is asked has as long as any other, for that and after it
def stays(then):
    c = http.client.HTTPConnection(HOME, PORT, timeout=9, source_address=('192.168.77.15', 0))
    c.request('GET', '/', headers={'Host': '%s:%d' % (HOME, PORT)})
    c.getresponse().read()
    try:
        if then:
            c.putrequest('POST', '/k', skip_host=True)
            for k, v in {**Http(HOME, PORT).headers(), 'Content-Length': '64'}.items():
                c.putheader(k, v)
            c.endheaders(bytes(32))
            time.sleep(5.5)
            c.send(bytes(32))
            r = c.getresponse()
            r.read()
            used.append(r.status)
        began = time.monotonic()
        if c.sock: # (none: it was closed with what it brought)
            select.select([c.sock], [], [], 7)
        idle[then] = time.monotonic() - began
    except (OSError, http.client.HTTPException) as e:
        used.append(repr(e))
    c.close()


idle, used = {}, []
stay = [threading.Thread(target=stays, args=(then,)) for then in (False, True)]
# (nor is one that brought a stream, once it ended)
ida = let_in('Ida', 2, '192.168.77.15')
kodi.do('remove ' + ida.id.hex())
while ida.told():
    pass
began = time.monotonic()
select.select([ida.stream.sock], [], [], 7)
idle['told'] = time.monotonic() - began
check(ida.stream.ended and 3 < idle['told'] < 6, 'idle: one that brought a stream stays for %.1f s' % idle['told'])
for t in stay:
    t.start()
for t in stay:
    t.join()
check(3 < idle.get(False, 0) < 6, 'idle: one that brought a file stays for %.1f s' % idle.get(False, 0))
check(used == [200], 'idle: one that is used for something that takes its time: %s' % used)
check(idle.get(True, 0) > 6.5, 'idle: ... and after it, for %.1f s' % idle.get(True, 0))
# a browser that does not read what it is told
for t in dribbles:
    t.join()
for what, (took, least, most) in drips.items():
    check(took < most + 5, 'slow: one that sends or takes %s letter by letter is let for %.0f s' % (what, took))
    check(took > least - 3, 'slow: %s has only %.0f s' % (what, took))
kodi.do('tell now 1 {"title":"y"}')
check(len(drips) == 3 and eva.order('up') == 'done', 'slow: who listens, after a minute')
most_at_once(4 << 20)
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
with open(os.path.join(work, 'phones'), 'w') as f:
    f.write(kodi.ask('phones', 'phones').split(' ', 1)[1].replace('|', '\n'))
kodi.p.send_signal(signal.SIGKILL)
check(p.ended() == 0, 'end: when the player goes away')

# ------------------------------------------------------------------------------- who answers while the player does not
def lets_in(sock, what):
    """The porter with somebody at that socket and nobody else, and the phone that was in"""
    global eva
    other = Kodi(stand_in, os.path.join(work, sock), os.path.join(work, 'phones'))
    p = Porter()
    time.sleep(0.3)
    eva.way = Way('192.168.77.13')
    try:
        eva.hello()
        check(eva.order('up') == 'done' and other.expect('order 1 ') is not None, 'rescue: ' + what)
    except (Refused, AssertionError, OSError) as e:
        check(False, 'rescue: %s: %r' % (what, e))
    return other, p


p = Porter()  # (kodi.sock is still there, and nobody at it)
check(p.ended() not in (None, 0), 'rescue: with nobody at any of the two doors it stays')
rescue, p = lets_in('rescue.sock', 'where the player died, who answers in its place')
rescue.quit()
check(p.ended() == 0, 'end: when who answers in the place of the player goes away')
os.unlink(os.path.join(work, 'kodi.sock'))
rescue, p = lets_in('rescue.sock', 'where the player is not, who answers in its place')
p.p.terminate()
check(p.ended(2) == 0, 'end: at once, when the system says so: %s' % p.p.poll())
kodi, p = lets_in('kodi.sock', 'with both there, the player')
check(not [x for x in rescue.all[-3:] if x.startswith('order 2')], 'rescue: with both there, the other one')
# (a player that stands still, all of it: it is there, and reads nothing)
kodi.p.send_signal(signal.SIGSTOP)
os.waitid(os.P_PID, kodi.p.pid, os.WSTOPPED)  # (one thread takes the signal: until it runs, the others answer)
t0 = time.monotonic()
try:
    eva.order('up')
    check(False, 'still: an answer of a player that does not move')
except (Refused, OSError, http.client.HTTPException):
    pass
check(p.ended() == 0 and 2 < time.monotonic() - t0 < 6, 'still: a player that does not answer is waited for %.1f s' % (time.monotonic() - t0))
p = Porter()
time.sleep(5.5)
eva.way = Way('192.168.77.13')
try:
    eva.hello()
    check(eva.order('up') == 'done', 'still: who answers in its place')
except (Refused, AssertionError, OSError, http.client.HTTPException) as e:
    check(False, 'still: who answers in its place: %r' % (e,))
kodi.p.send_signal(signal.SIGCONT)
check(p.ended(8) == 0, 'still: the player is not asked again')
# (and when somebody waits for an answer all the time)
kodi.p.send_signal(signal.SIGSTOP)
os.waitid(os.P_PID, kodi.p.pid, os.WSTOPPED)
p = Porter()
time.sleep(5.5)
eva.way = Way('192.168.77.13')
try:
    eva.hello()
    rescue.p.send_signal(signal.SIGSTOP)
    os.waitid(os.P_PID, rescue.p.pid, os.WSTOPPED)
    kodi.p.send_signal(signal.SIGCONT)
    try:
        eva.order('up')
        check(False, 'still: an answer of who does not move')
    except (Refused, OSError, http.client.HTTPException):
        pass
except (AssertionError, OSError, http.client.HTTPException) as e:
    check(False, 'still: who answers in its place, before it stands still: %r' % (e,))
check(p.ended(8) == 0, 'still: who waits for an answer keeps the rest from the player')
rescue.p.send_signal(signal.SIGCONT)
p = Porter()
time.sleep(0.3)
eva.way = Way('192.168.77.13')
try:
    eva.hello()
    check(eva.order('up') == 'done', 'still: the player, that moves again')
except (Refused, AssertionError, OSError, http.client.HTTPException) as e:
    check(False, 'still: the player, that moves again: %r' % (e,))
# (that of a phone with a key, hades-key-web.service: the player is there, and it does not go to it)
p.p.terminate()
p.ended()
p = Porter('!' + os.path.join(work, 'kodi.sock'))
time.sleep(0.3)
eva.way = Way('192.168.77.13')
kodi.lines[:], rescue.lines[:] = [], []
try:
    eva.hello()
    check(eva.order('down') == 'done' and rescue.expect('order 2 ') is not None and not [x for x in kodi.lines if x.startswith('order')], 'key: who answers a phone with a key')
except (Refused, AssertionError, OSError, http.client.HTTPException) as e:
    check(False, 'key: who answers a phone with a key: %r' % (e,))
p.p.terminate()
p.ended()
p = Porter()
time.sleep(0.3)
check(status() == 200, 'end: with the player there')
kodi.quit()
check(p.ended() == 0, 'end: when the player ends')
rescue.quit()

# a player that was not told that who listened went away: it is told when it says more to that one
alone = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
alone.bind(os.path.join(work, 'alone.sock'))
alone.listen(1)
p = Porter(os.path.join(work, 'alone.sock'))
end, _ = alone.accept()
end.settimeout(3)
try:
    said = end.recv(100)
    check(said[:1] == b'\x01' and len(said) == 5, 'phone: what a player is asked first: %s' % said)
    end.send(b'\x02' + struct.pack('<I', 7777) + b'x')
    said = end.recv(100)
except socket.timeout:
    said = None
check(said == b'\x03' + struct.pack('<I', 7777), 'phone: what is said to who went away long ago: %s' % said)
end.close()
check(p.ended() == 0, 'end: when that player goes away')
p = Porter('!' + os.path.join(work, 'kodi.sock'))
check(p.ended() not in (None, 0), 'key: with nobody there it stays')
said = open(os.path.join(work, 'porter.log'), errors='replace').read()
check('Sanitizer' not in said and 'runtime error' not in said, 'a sanitizer: ' + said[-600:])
print(('PASSED' if not failed else 'FAILED') + ': %d failed of %d checks' % (failed, checks))
sys.exit(failed != 0)
