# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Who may use Kodi's remote control (JSON-RPC), and what is read of who may not: Kodi's own servers (remote_test.cpp).

Kodi's port 9090 asks for no password and its web server on 8080 may have none, and any page that is open in a browser of
the house can make that browser send something to both. usage: remote_test.py <remote_test>   (in a network of its own)"""
import atexit
import base64
import json
import os
import random
import re
import socket
import struct
import subprocess
import sys
import threading
import time

TV, TCP, WEB, OPEN = '192.168.77.1', 9090, 8080, 8081
EVIL = 'http://evil.example'
FIREFOX = {'User-Agent': 'Mozilla/5.0 (X11; Linux x86_64; rv:140.0) Gecko/20100101 Firefox/140.0', 'Accept-Language': 'es-ES,es;q=0.8'}
PASSWORD = {'Authorization': 'Basic ' + base64.b64encode(b'kodi:secret').decode()}
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        print('FAIL: ' + what, flush=True)


for args in ('link set lo up', 'link add web0 type dummy', 'addr add 192.168.77.1/24 dev web0', 'link set web0 up'):
    subprocess.run(['ip'] + args.split(), check=True)


class Kodi:
    def __init__(self):
        self.said, self.log, self.began = [], [], time.monotonic()
        self.p = subprocess.Popen([sys.argv[1], str(TCP), str(WEB), str(OPEN)], stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  stderr=subprocess.PIPE, text=True, errors='replace')
        threading.Thread(target=self.read, args=(self.p.stdout, self.said), daemon=True).start()
        self.errors = threading.Thread(target=self.read, args=(self.p.stderr, self.log), daemon=True)
        self.errors.start()
        self.wait('ready')

    def read(self, pipe, into):
        for line in pipe:
            into.append(line.rstrip('\n'))

    def wait(self, word, seconds=5):
        end = time.monotonic() + seconds
        while time.monotonic() < end:
            if word in self.said:
                self.said.remove(word)
                return True
            if self.p.poll() is not None:
                break
            time.sleep(0.01)
        return False

    def tell(self, line):
        self.p.stdin.write(line + '\n')
        self.p.stdin.flush()
        return self.wait('ready')

    def done(self, wait=0.0, of=0):
        """What it has carried out since this was last asked; waits for as many as there should be"""
        time.sleep(wait)
        end = time.monotonic() + 2
        while sum(line.startswith('carried out: ') for line in self.said) < of and time.monotonic() < end:
            time.sleep(0.002)
        # (what it says on being asked comes after all that it said before: none is left for the next one)
        self.tell('sync')
        done = [line[len('carried out: '):] for line in self.said if line.startswith('carried out: ')]
        self.said[:] = [line for line in self.said if not line.startswith('carried out: ')]
        return done

    def memory(self):
        with open(f'/proc/{self.p.pid}/status') as f:
            return int(re.search(r'VmRSS:\s+(\d+)', f.read())[1]) >> 10


def call(method, **params):
    return json.dumps({'jsonrpc': '2.0', 'method': method, 'id': 1, **({'params': params} if params else {})}).encode()


UP = call('Input.Up')


def typed(text):
    """What is carried out when that text comes, whole and as it was"""
    total = 2166136261
    for c in text.encode():
        total = (total ^ c) * 16777619 % 2**32
    return [f'tcp input.sendtext {len(text)}:{total}']


def connect(port=TCP):
    s = socket.create_connection((TV, port), 5)
    s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
    s.settimeout(5)
    return s


def rest(s, seconds=3.0, until=None):
    """What comes, and whether the other side closed it"""
    s.settimeout(seconds)
    data = b''
    try:
        while not (until and until in data):
            more = s.recv(65536)
            if not more:
                return data, True
            data += more
    except TimeoutError:
        return data, False
    except OSError:
        return data, True
    return data, False


def send(s, *parts, wait=0.05):
    try:
        for part in parts:
            s.sendall(part)
            time.sleep(wait)
    except OSError:
        pass


def head(first, headers):
    return (first + '\r\n' + ''.join(f'{k}: {v}\r\n' for k, v in headers.items()) + '\r\n').encode('latin-1')


def web(port, path='/jsonrpc', body=None, verb=None, **more):
    """A request to the web server: its status, headers and body"""
    headers = {'Host': f'{TV}:{port}', 'Connection': 'close'}
    headers.update(PASSWORD if port == WEB else {})
    headers.update({k.replace('_', '-'): v for k, v in more.items()})
    if body is not None:
        headers['Content-Length'] = len(body)
    s = connect(port)
    send(s, head(f'{verb or ("GET" if body is None else "POST")} {path} HTTP/1.1', headers) + (body or b''), wait=0)
    data, _ = rest(s)
    s.close()
    top, _, content = data.partition(b'\r\n\r\n')
    return int(top.split()[1]) if top else 0, top.decode('latin-1').lower(), content


def asks(method, **params):
    text = call(method, **params).decode()
    return '/jsonrpc?request=' + ''.join(c if c.isalnum() else '%%%02X' % ord(c) for c in text)


class Socket:
    """A WebSocket, as a browser or a program opens it"""

    def __init__(self, origin=None, host=f'{TV}:{TCP}', then=b'', **more):
        self.s = connect()
        headers = {'Host': host, 'Upgrade': 'websocket', 'Connection': 'Upgrade', 'Sec-WebSocket-Version': '13',
                   'Sec-WebSocket-Key': base64.b64encode(os.urandom(16)).decode()}
        if origin is not None:
            headers.update({'Origin': origin, **FIREFOX})
        headers.update({k.replace('_', '-'): v for k, v in more.items()})
        send(self.s, head('GET /jsonrpc HTTP/1.1', headers) + then, wait=0)
        data, self.closed = rest(self.s, until=b'\r\n\r\n')
        self.status = int(data.split()[1]) if data else 0
        self.data = data.partition(b'\r\n\r\n')[2]

    @staticmethod
    def frame(data, opcode=1, last=True, length=None, mask=b'\x11\x22\x33\x44'):
        n = len(data) if length is None else length
        size = bytes([0x80 | n]) if n < 126 else b'\xfe' + struct.pack('>H', n) if n < 65536 else b'\xff' + struct.pack('>Q', n)
        return bytes([(0x80 if last else 0) | opcode]) + size + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(data))

    def answer(self, seconds=3.0):
        self.s.settimeout(seconds)
        try:
            while len(self.data) < 2 or len(self.data) < 2 + self.data[1]:
                more = self.s.recv(4096)
                if not more:
                    return None
                self.data += more
        except OSError:
            return None
        n = 2 + self.data[1]
        text, self.data = self.data[2:n], self.data[n:]
        return text

    def close(self):
        self.s.close()


kodi = Kodi()


@atexit.register
def reports():
    """What the sanitizers said, also if it was the last that it did"""
    if kodi.p.poll() is None:
        kodi.p.kill()
    kodi.errors.join(5)
    for line in kodi.log:
        if 'ERROR: ' in line or 'runtime error' in line or 'SUMMARY' in line or re.match(r'\s+#[0-6] ', line):
            print(line)


# ------------------------------------------------------------------------------- programs, as ever
s = connect()
send(s, UP)
check(b'"input.up"' in rest(s, until=b'}')[0] and kodi.done(of=1) == ['tcp input.up'], 'program: a request of JSON')
send(s, b'\r\n' + UP + UP + b'\n')
check(rest(s, 1)[0].count(b'input.up') == 2 and kodi.done(of=2) == ['tcp input.up'] * 2, 'program: two more on the same connection')
s.close()
s = connect()
send(s, *(bytes([c]) for c in b' \n[' + UP + b',' + UP + b']'), wait=0.002)
check(rest(s, until=b']')[0].count(b'input.up') == 2 and kodi.done(of=2) == ['tcp input.up'] * 2, 'program: a list, letter by letter')
s.close()
s = connect()
send(s, b'\xef', b'\xbb\xbf', UP)
check(b'"input.up"' in rest(s, until=b'}')[0] and kodi.done(of=1) == ['tcp input.up'], 'program: one that says that it is UTF-8 first')
s.close()
s = connect()
send(s, b'{', *(UP[i:i + 9] for i in range(1, len(UP), 9)), wait=0.02)
s.shutdown(socket.SHUT_WR)
data, closed = rest(s)
check(b'"input.up"' in data and closed and kodi.done(of=1) == ['tcp input.up'], 'program: one that says no more and waits for the answer')
s.close()

# ------------------------------------------------------------------------------- what is no JSON, on the port of JSON
BODY = UP + b' ' * 3000


def post(verb='POST', path='/', **more):
    return head(f'{verb} {path} HTTP/1.1', {'Host': f'{TV}:{TCP}', 'Content-Length': len(BODY), 'Origin': EVIL,
                                           'Content-Type': 'text/plain;charset=UTF-8', **FIREFOX, **more})


def http(what, *parts, wait=0.05, status=b'400'):
    s = connect()
    send(s, *parts, wait=wait)
    data, closed = rest(s)
    done = kodi.done(0.1)
    check(not done, f'http: {what}: carried out {done}')
    check(closed, f'http: {what}: the connection goes on')
    check(not status or data.split()[1:2] == [status], f'http: {what}: the answer {data[:60]}')
    s.close()


http('a page of another site, all at once', post() + BODY)
http('... its body in another packet', post(), BODY)
http('... its first letter in one of its own', b'P', post()[1:], BODY)
http('... letter by letter', *(bytes([c]) for c in post()), BODY, wait=0.001)
http('... after a line', b'\r\n', post(), BODY)
http('... a long address', post(path='/' + 'a' * 9000), BODY)
for verb in ('GET', 'PUT', 'DELETE', 'OPTIONS', 'PROPFIND', 'patch', 'X'):
    http(f'... the verb {verb}', post(verb), BODY)
http('headers that do not end', b'GET / HTTP/1.1\r\nX: ' + b'a' * 20000 + UP, UP)
http('JSON in the address', b'GET /' + UP.replace(b' ', b'') + b' HTTP/1.1\r\n\r\n', UP)
http('no more than words', b'hello ' + UP, b'\r\n\r\n', UP)
http('what TLS begins with, and JSON where a page can put it', b'\x16\x03\x01\x02\x00\x01\x00\x01\xfc\x03\x03' + os.urandom(32).replace(b'{', b'x') + UP, UP, status=None)
http('a "}" first', b'}' + UP, status=None)

# ------------------------------------------------------------------------------- WebSockets: who opens them
TV_NAMES = (TV, 'hades-tv', 'HADES-TV', 'hades-tv.local', 'hades-tv.lan', 'tele.home.arpa', 'localhost', '[fd00::12]')


def opens(what, good, **how):
    w = Socket(**how)
    if good:
        w.s.sendall(w.frame(UP))
        check(w.status == 101 and b'input.up' in (w.answer() or b''), f'websocket: {what} is let in: {w.status}')
        check(kodi.done(of=1) == ['tcp input.up'], f'websocket: {what} is heard')
    else:
        send(w.s, w.frame(UP), UP)
        closed = rest(w.s)[1]
        done = kodi.done(0.05)
        check(w.status == 403 and closed and not done, f'websocket: {what} is refused: {w.status}, closed {closed}, carried out {done}')
    w.close()


opens('a program', True)
opens('a program that calls it as it likes', True, host='tele.example.com:9090')
for name in TV_NAMES: # (Chorus2: the page of 8080 opens it at the name that the page has)
    opens(f"Kodi's own page at {name}", True, origin=f'http://{name}:8080', host=f'{name}:9090')
opens("Kodi's own page, over TLS", True, origin=f'https://{TV}:8443')
for origin in ('chrome-extension://nmmhkkegccagdldgiimedpiccmgmieda', 'moz-extension://2c127fa4-62c7-7e4f-90e5-472b45eecfdc',
               'safari-web-extension://2C127FA4-62C7-7E4F-90E5-472B45EECFDC', 'capacitor://localhost', 'https://localhost'):
    opens(f'what is no page of a site, {origin}', True, origin=origin)
for origin in (EVIL, 'https://evil.example', 'null', 'NULL', '', 'file://', f'http://{TV}.evil.example', f'http://{TV}@evil.example',
               f'http://evil.example/{TV}', f'http://evil.example:{TV}', 'http://192.168.77.10:8080', 'http://', '://', 'http',
               f'http://{TV} http://evil.example', 'https://localhost.evil.example', 'x' * 9000):
    opens(f'a page of another site, "{origin[:40]}",', False, origin=origin)
# (a page whose own name is the address of the TV for a while)
opens('a page that is at the address of the TV', False, origin='http://evil.example:9090', host='evil.example:9090')
opens('... whose name ends as if it were of the house', False, origin='http://local.evil.example', host='local.evil.example')
opens('... and says that it was sent somewhere else', False, origin='http://evil.example', host='evil.example', X_Forwarded_Host=TV)
opens('... with a name in brackets', False, origin='http://[evil]', host='[evil]')
opens('an old one, that says it in another header', False, Sec_WebSocket_Version='8', Sec_WebSocket_Origin=EVIL)
s = Socket(origin=EVIL, then=Socket.frame(UP) + UP)
check(s.status == 403 and not kodi.done(0.1), 'websocket: a page of another site that does not wait')
s.close()
s = Socket(then=Socket.frame(UP))
check(b'input.up' in (s.answer() or b'') and kodi.done(of=1) == ['tcp input.up'], 'websocket: a program that does not wait')
s.close()

kodi.tell('allow https://Kodi.example.com/ file://')
opens('a page that is let in', True, origin='https://kodi.example.com', host='127.0.0.1:9090')
opens('a file that is let in', True, origin='file://')
opens('a page of another site, with others let in,', False, origin='https://kodi.example.com.evil.example')
opens('... with another port', False, origin='https://kodi.example.com:444')
kodi.tell('allow')

refusals = [line for line in kodi.log if 'Remote control: refused' in line]
check(0 < len(refusals) <= 1 + (time.monotonic() - kodi.began) / 60, f'log: more than one line a minute: {len(refusals)}')
check(any('the origin "http://evil.example"' in line and '<alloworigin>http://evil.example</alloworigin>' in line and
          'advancedsettings.xml' in line for line in refusals), f'log: it does not say who was refused and how to let it in: {refusals[:1]}')

# ------------------------------------------------------------------------------- WebSockets: what comes in them
TEXT = ' '.join(map(str, range(700)))[:2500]
LONG, TYPED = call('Input.SendText', text=TEXT), typed(TEXT)


def comes(w, what):
    check(b'input.sendtext' in (w.answer() or b''), f'frames: {what}: it is not answered')
    done = kodi.done(of=1)
    check(done == TYPED, f'frames: {what}: it is not what was sent: {done}')


w = Socket()
cut = Socket.frame(LONG[:900], last=False), Socket.frame(LONG[900:1800], 0, False), Socket.frame(b'?', 9), Socket.frame(LONG[1800:], 0)
send(w.s, *cut)
check(w.answer() == b'?', 'frames: a ping in the middle of a message')
comes(w, 'a message in three, each when it comes')
send(w.s, cut[0] + cut[1][:300], cut[1][300:], cut[3])
comes(w, '... the first with a part of the next')
# (a good message, however it comes: in any pieces, in any packets, with what keeps a connection alive in the middle)
order = random.Random(1)
for n in range(24):
    at = sorted(order.sample(range(1, len(LONG)), n % 6))
    parts = [LONG[a:b] for a, b in zip([0] + at, at + [len(LONG)])]
    stream, pings = b'', []
    for i, part in enumerate(parts):
        stream += Socket.frame(part, 0 if i else 1, i == len(parts) - 1, mask=order.randbytes(4))
        if i < len(parts) - 1:
            for _ in range(order.randrange(3)):
                pings.append(order.randbytes(order.choice((0, 1, 125))))
                stream += Socket.frame(pings[-1], 9) + Socket.frame(b'!', 10)
    at = sorted(order.sample(range(1, len(stream)), order.randrange(9)))
    send(w.s, *(stream[a:b] for a, b in zip([0] + at, at + [len(stream)])), wait=0.004)
    check(all(w.answer() == ping for ping in pings), f'frames: message {n}: a ping in the middle of it')
    comes(w, f'message {n}, of {len(parts)} pieces in {len(at) + 1} packets')
whole = Socket.frame(LONG)
for at in (1, 2, 3, 5, 7, 8, 9, len(whole) - 4, len(whole) - 1): # (where the length, the mask and the end are)
    send(w.s, whole[:at], whole[at:])
    comes(w, f'one cut at {at}')
send(w.s, Socket.frame(UP) + Socket.frame(UP) + whole)
check(all(w.answer() for _ in range(3)) and len(kodi.done(of=3)) == 3, 'frames: three at once')
w.close()
for length in (2**64 - 1, 2**64 - 10, 2**64 - 14, 2**63, 2**32):
    w = Socket()
    send(w.s, b'\x81\xff' + struct.pack('>Q', length) + b'\x11\x22\x33\x44' + UP)
    check(kodi.p.poll() is None and not kodi.done(0.05), f'frames: one that says to have {length} bytes')
    w.close()
w = Socket()
for i in range(9):
    try:
        w.s.sendall(Socket.frame(b'{"' if not i else b' ' * 1, 0 if i else 1, False))
    except OSError:
        break
piece = Socket.frame(b' ' * 50000, 0, False)
sent = 0
try:
    while sent < 40 << 20:
        w.s.sendall(piece)
        sent += len(piece)
except OSError:
    pass
check(sent < 20 << 20, f'frames: a message that does not end: {sent >> 20} MB are taken')
w.close()

# ------------------------------------------------------------------------------- how many
silent = [connect() for _ in range(80)]
time.sleep(0.5)
check(sum(rest(s, 0.01)[1] for s in silent) == 16, 'many: of 80 that say nothing, those that go are not 16')
check(all(rest(s, 0.01)[1] for s in silent[:16]), 'many: those that go are not the first')
talk, heard = [], 0
for _ in range(64):
    talk.append(connect())
    send(talk[-1], UP, wait=0)
    heard += b'input.up' in rest(talk[-1], until=b'}')[0]
check(heard == 64, f'many: of 64 that ask while 64 say nothing, {heard} are heard')
s = connect()
check(rest(s)[1], 'many: one more than there is room for')
s.close()
for s in talk + silent:
    s.close()
time.sleep(0.5)
check(kodi.done(of=64) == ['tcp input.up'] * 64, 'many: one action for each of the 64 replies')
opens('a program, once there is room', True)

# ------------------------------------------------------------------------------- the web server
MOVIES, NOTIFY = asks('VideoLibrary.GetMovies'), asks('JSONRPC.NotifyAll', sender='x', message='y')
PLUGIN, FOLDER = asks('Files.GetDirectory', directory='plugin://plugin.video.x/?do=it'), asks('Files.GetDirectory', directory='special://profile/addon_data')
APP = {'User-Agent': 'okhttp/5.1.0'}
JSON = {'Content-Type': 'application/json'}


def page(what, good, port, *args, status=None, **more):
    got = web(port, *args, **more)
    done = kodi.done(of=int(good))
    check((got[0] == 200) == good and bool(done) == good and (good or got[0] == (status or 403)), f'web: {what}: {got[0]}, carried out {done}')
    check('access-control' not in got[1], f'web: {what}: it lets other sites read')


check(web(WEB, body=UP, Authorization='Basic eDp5')[0] == 401 and not kodi.done(), 'web: without the password')
for port, name in ((WEB, 'with a password'), (OPEN, 'with none')):
    own = f'http://{TV}:{port}'
    page(f'{name}, a program', True, port, body=UP, **APP, **JSON)
    page(f'{name}, a program that does not say what it sends', True, port, body=UP, **APP)
    page(f'{name}, a program that reads', True, port, MOVIES, **APP)
    page(f'{name}, a program that asks for more with an address', True, port, NOTIFY, **APP)
    page(f'{name}, a program that wants it in a script', True, port, MOVIES + '&jsonp=x', **APP)
    page(f"{name}, Kodi's page", True, port, body=UP, Origin=own, Referer=own + '/', **FIREFOX, **JSON)
    page(f"{name}, Kodi's page, that reads", True, port, MOVIES, Referer=own + '/', **FIREFOX)
    page(f"{name}, Kodi's page, that wants it in a script", True, port, MOVIES + '&callback=x', Referer=own + '/', **FIREFOX)
    page(f"{name}, Kodi's page, a folder of an add-on", True, port, PLUGIN, Referer=own + '/', **FIREFOX)
    page(f'{name}, who writes the address', True, port, MOVIES, **FIREFOX)
    page(f'{name}, who writes the address of a folder', True, port, FOLDER, **FIREFOX)
    page(f'{name}, an extension of the browser', True, port, body=UP, Origin='moz-extension://2c127fa4', **FIREFOX, **JSON)
    for origin in (EVIL, 'null', 'http://192.168.77.10'):
        page(f'{name}, a page of {origin} that says nothing of what it sends', False, port, body=UP, Origin=origin, **FIREFOX)
        page(f'{name}, a page of {origin} that sends words', False, port, body=UP, Origin=origin, Content_Type='text/plain', **FIREFOX)
        page(f'{name}, a page of {origin} that reads', False, port, MOVIES, Origin=origin, **FIREFOX)
    for whose in ({}, {'Referer': EVIL + '/x'}, {'Referer': EVIL + f'/{own}/'}):
        page(f'{name}, a script for a page ({whose})', False, port, MOVIES + '&jsonp=x', **FIREFOX, **whose)
        page(f'{name}, a script for a page ({whose}), by its other name', False, port, MOVIES + '&callback=x', **FIREFOX, **whose)
        page(f'{name}, a picture that calls the add-ons ({whose})', False, port, NOTIFY, **FIREFOX, **whose)
        page(f'{name}, a picture that runs an add-on ({whose})', False, port, PLUGIN, **FIREFOX, **whose)
        page(f'{name}, ... in a list ({whose})', False, port, '/jsonrpc?request=[' + PLUGIN.partition('=')[2] + ']', **FIREFOX, **whose)
        page(f'{name}, ... with HEAD ({whose})', False, port, PLUGIN, verb='HEAD', **FIREFOX, **whose)
    page(f'{name}, words, from nobody', False, port, body=UP, Content_Type='text/plain', status=415, **APP)
# (a page whose own name is the address of the TV has no password to send, and the server may ask for none)
AT = {'Host': 'evil.example:8081'}
page('a page at the address of the TV that reads', False, OPEN, MOVIES, **AT, **FIREFOX)
page('... that says to be a program', False, OPEN, MOVIES, **AT, **APP, Accept_Language='')
page('... that says that it was sent somewhere else', False, OPEN, MOVIES, X_Forwarded_Host=TV, **AT, **FIREFOX)
page('... that asks for more', False, OPEN, body=UP, Origin='http://evil.example:8081', **AT, **FIREFOX, **JSON)
page('... and says that it was sent somewhere else', False, OPEN, body=UP, Origin='http://evil.example:8081', X_Forwarded_Host='evil.example', **FIREFOX, **JSON)
page('a program, with a name of its own', True, OPEN, body=UP, Host='kodi.example.com', **APP, **JSON)
# (something in front of Kodi, with a name of the Internet)
FRONT = {'Host': '127.0.0.1:8080', 'X-Forwarded-Host': 'kodi.example.com', 'Origin': 'https://kodi.example.com'}
page('with a password, a page at the name of what is in front', True, WEB, body=UP, **FRONT, **FIREFOX, **JSON)
page('with none, a page at the name of what is in front', False, OPEN, body=UP, **FRONT, **FIREFOX, **JSON)
kodi.tell('allow https://kodi.example.com')
page('with none, a page at the name of what is in front, let in', True, OPEN, body=UP, **FRONT, **FIREFOX, **JSON)
page('... that reads', True, OPEN, MOVIES, Host='kodi.example.com', **FIREFOX)
page('with none, a page of another site, with that one let in', False, OPEN, body=UP, Origin=EVIL, **FIREFOX, **JSON)

# A cut after the backslash must keep the next quote and the closing brace in the title.
for title,cut in [('Episode "}"', b'\\'), ('Season {1}', b'Season '), ('Movie ] }', b'Movie ')]:
    request = call('Input.SendText', text=title)
    at = request.index(cut) + len(cut)
    with connect() as s:
        send(s, request[:at], request[at:])
        check(b'input.sendtext' in rest(s, until=b'}')[0] and kodi.done(of=1) == typed(title),
              f'text intact across reads: {title}')

# Run this group last. A deliberately slow negative control can finish a command
# much later and make an unrelated delivery check see an extra button press.
# ------------------------------------------------------------------------------- JSON that does not end
s = connect()
text = TEXT * 1200
long = call('Input.SendText', text=text)
s.sendall(long)
check(b'input.sendtext' in rest(s, 15, until=b'}')[0] and kodi.done(of=1) == typed(text), 'long: a request of 3 MB')
s.close()
before = kodi.memory()
s, sent = connect(), 0
try:
    s.sendall(b'{"a":"')
    while sent < 64 << 20:
        s.sendall(b'x' * 65536)
        sent += 65536
except OSError:
    pass
check(sent < 32 << 20, f'long: a request that does not end: {sent >> 20} MB are taken')
send(s, b'"}' + UP)
check(not kodi.done(0.1), 'long: what comes after it')
s.close()
check(kodi.p.poll() is None, 'long: it goes on')

# ------------------------------------------------------------------------------- the end
kodi.p.stdin.write('quit\n')
kodi.p.stdin.flush()
try:
    check(kodi.p.wait(10) == 0, f'end: {kodi.p.returncode}')
except subprocess.TimeoutExpired:
    kodi.p.kill()
    check(False, 'end: it does not end')
kodi.errors.join(5)
check(not any('Sanitizer' in line or 'runtime error' in line for line in kodi.log), 'end: a sanitizer has something to say')
print(('PASSED' if not failed else 'FAILED') + f': {failed} failed of {checks} checks')
sys.exit(bool(failed))
