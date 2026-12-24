# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""What nobody would send, to what listens in the network: good requests that are changed, cut, mixed and made longer, in
any pieces, left half way and closed in any way. The same ones for the same number. The servers go on answering what is
good, take no more memory, and end as they were told to, without a report of the sanitizers they were built with.

usage: wire_test.py <remote_test> <rounds> [<seed>]                                     Kodi's own, of JSON-RPC
       wire_test.py <hades-web> <phone_stand_in> <page folder> <work folder> <rounds> [<seed>]     the porter
(in a network of its own)"""
import base64
import collections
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

args = sys.argv[1:]
PORTER = len(args) > 3
rounds, seed = ([int(n) for n in args[4 if PORTER else 1:]] + [1])[:2]
pick = random.Random(seed)
TV, NOBODY = '192.168.77.1', 'http://evil.example'
failed = checks = 0


def check(good, what):
    global failed, checks
    checks += 1
    if not good:
        failed += 1
        if failed <= 20:
            print('FAIL: ' + what, flush=True)


for line in ('link set lo up', 'link add web0 type dummy', 'addr add 192.168.77.1/24 dev web0', 'link set web0 up',
             *('addr add 192.168.77.%d/32 dev lo' % n for n in range(10, 23))):
    subprocess.run(['ip'] + line.split(), check=True)

# ------------------------------------------------------------------------------- what is good
NUMBERS = [b'0', b'-1', b'1', b'125', b'126', b'127', b'65535', b'65536', b'2147483648', b'4294967295', b'18446744073709551615',
           b'99999999999999999999', b'1e999', b'.', b'-', b'0x10']


def head(first, *lines):
    return '\r\n'.join((first,) + tuple(line for line in lines if line) + ('', '')).encode('latin-1')


def call(method, **params):
    return json.dumps({'jsonrpc': '2.0', 'method': method, 'id': pick.randrange(100), **({'params': params} if params else {})}).encode()


def frame(data, opcode=1, last=True):
    n, mask = len(data), pick.randbytes(4)
    size = bytes([0x80 | n]) if n < 126 else b'\xfe' + struct.pack('>H', n) if n < 65536 else b'\xff' + struct.pack('>Q', n)
    return bytes([(0x80 if last else 0) | opcode]) + size + mask + bytes(c ^ mask[i % 4] for i, c in enumerate(data))


def some_call():
    return pick.choice((lambda: call('Input.Up'), lambda: call('JSONRPC.Ping'), lambda: call('VideoLibrary.GetMovies', limits={'end': 5}),
                        lambda: call('Input.SendText', text='x' * pick.randrange(3000), done=True),
                        lambda: b'[' + call('Input.Up') + b',' + call('Input.Down') + b']', lambda: b' \r\n' + call('Input.Up')))()


def address(port):
    return '%s:%d' % (TV, port)


def socket_of_kodi():
    """A WebSocket and what it sends"""
    version = pick.choice(('13', '13', '13', '8', '7'))
    out = [head('GET /jsonrpc HTTP/1.1', 'Host: ' + address(9090), 'Upgrade: websocket', 'Connection: Upgrade', 'Sec-WebSocket-Version: ' + version,
                'Sec-WebSocket-Key: ' + base64.b64encode(pick.randbytes(16)).decode(),
                pick.choice(('', 'Origin: http://' + address(8080), 'Origin: ' + NOBODY)), pick.choice(('', 'Sec-WebSocket-Protocol: jsonrpc.xbmc.org')))]
    for _ in range(pick.randrange(6)):
        text, kind = some_call(), pick.randrange(6)
        if kind == 0:
            out.append(frame(pick.randbytes(pick.randrange(126)), pick.choice((8, 9, 10))))
        elif kind == 1:
            cuts = sorted(pick.randrange(len(text) + 1) for _ in range(pick.randrange(1, 5)))
            pieces = [text[a:b] for a, b in zip([0] + cuts, cuts + [len(text)])]
            for n, piece in enumerate(pieces):
                out.append(frame(piece, 0 if n else 1, n + 1 == len(pieces)))
                if not pick.randrange(4):
                    out.append(frame(b'?', pick.choice((9, 10))))
        else:
            out.append(frame(text, pick.choice((1, 1, 1, 2))))
    return 9090, out


def plain_of_kodi():
    return 9090, [some_call() for _ in range(1 + pick.randrange(4))]


def web_of_kodi():
    port = pick.choice((8080, 8081))
    lines = ['Host: ' + address(port), pick.choice(('', 'Connection: close', 'Connection: keep-alive')),
             pick.choice(('', 'Origin: http://' + address(port), 'Origin: ' + NOBODY)), pick.choice(('', 'Accept-Language: es')),
             pick.choice(('', 'Referer: http://%s/x' % address(port))), pick.choice(('', 'X-Forwarded-Host: kodi.example.com')),
             pick.choice(('', 'Range: bytes=0-4', 'Range: bytes=5-,-3', 'If-Modified-Since: Tue, 22 Dec 2026 10:00:00 GMT'))]
    if port == 8080 and pick.randrange(8):
        lines.append('Authorization: Basic ' + base64.b64encode(b'kodi:secret').decode())
    if pick.randrange(2):
        body = some_call()
        return port, [head('POST /jsonrpc HTTP/1.1', *lines, 'Content-Type: application/json', 'Content-Length: %d' % len(body)), body]
    asked = ''.join('%%%02X' % c for c in some_call()[:800])
    return port, [head('%s /jsonrpc%s HTTP/1.1' % (pick.choice(('GET', 'GET', 'HEAD', 'OPTIONS')),
                                                 pick.choice(('', '?request=' + asked, '?jsonp=x&request=' + asked))), *lines)]


def of_porter():
    kind = pick.randrange(10)
    lines = ['Host: ' + address(8420), pick.choice(('', 'Connection: close')), pick.choice(('', '', 'Sec-Fetch-Site: same-origin', 'Sec-Fetch-Site: cross-site'))]
    if kind < 4:
        path = pick.choice(('/', '/page.css', '/now.js', '/jost.ttf', '/lang/es_es.json', '/noble.js', '/nothing'))
        return 8420, [head('%s %s HTTP/1.1' % (pick.choice(('GET', 'GET', 'HEAD')), path), *lines, pick.choice(('', 'Accept-Encoding: gzip, br')),
                           pick.choice(('', 'If-None-Match: "0123"')))]
    if kind == 9:
        return 8420, [head('GET /a/%s/%s/%s HTTP/1.1' % (pick.randbytes(8).hex(), pick.randbytes(16).hex(), pick.choice(('pause', 'moment-1'))), *lines)]
    # (a box: what it is, of whom, and what only Kodi opens)
    box = bytes([pick.choice((1, 2, 3, 16, 17, 18, pick.randrange(256)))]) + pick.randbytes(pick.choice((0, 8, 16, 48, 96, 200, 2000, 33000)))
    return 8420, [head('POST %s HTTP/1.1' % pick.choice(('/k', '/k', '/s')), *lines, 'Origin: http://' + address(8420),
                       'Content-Type: application/x-hades-box', pick.choice(('Content-Length: %d' % len(box), 'Transfer-Encoding: chunked'))), box]


# ------------------------------------------------------------------------------- what is not
WORDS = [b'\r\n', b'\r\n\r\n', b'\n', b' ', b'{', b'[', b']', b'}', b'"', b'\\u0000', b'\\ud800', b'\0', b'\xff', b'\xef\xbb\xbf', b':', b'%', b'%00', b'&', b'?', b'=', b'\x81\xff',
         b'\x81\xfe', b'\x01\x80', b'\x80\x80', b'\x88\x82', b'\x8a\x80', b'\xff' * 8, b'\x7f' + b'\xff' * 7, b'Transfer-Encoding: chunked\r\n', b'Content-Length: 5\r\n',
         b'Upgrade: websocket\r\n', b'Sec-WebSocket-Version: 13\r\n', b'Origin: null\r\n', b'Host: x\r\n', b'GET / HTTP/1.1\r\n', b'"method":', b'0\r\n\r\n', b'ffffffffffffffff\r\n']


def change(data, others):
    at = pick.randrange(len(data) + 1)
    some = pick.randrange(min(len(data) - at, 64) + 1)
    kind = pick.randrange(10)
    if kind == 0 and at < len(data): # one byte
        return data[:at] + pick.randbytes(1) + data[at + 1:]
    if kind == 1: # one bit
        return data[:at] + bytes([data[at] ^ 1 << pick.randrange(8)]) + data[at + 1:] if at < len(data) else data
    if kind == 2: # less
        return data[:at] + data[at + some:]
    if kind == 3: # twice, or many times
        return data[:at] + data[at:at + some] * pick.choice((2, 2, 2, 500)) + data[at + some:]
    if kind == 4: # cut
        return data[:at]
    if kind < 7: # a word, or many
        return data[:at] + pick.choice(WORDS) * pick.choice((1, 1, 1, 1 + pick.randrange(3000))) + data[at:]
    if kind == 7: # another number
        found = re.search(rb'[0-9]+', data[at:])
        return data[:at + found.start()] + pick.choice(NUMBERS) + data[at + found.end():] if found else data
    if kind == 8: # a piece of another
        other = pick.choice(others)
        return data[:at] + other[pick.randrange(len(other) + 1):][:512] + data[at:]
    lines = data.split(b'\r\n') # lines in another order
    pick.shuffle(lines)
    return b'\r\n'.join(lines)


# ------------------------------------------------------------------------------- to whom
class Server:
    """The program, its log and what it takes"""

    def __init__(self):
        self.log, self.kodi = [], None
        if PORTER:
            import phone
            program, stand_in, page, work = args[:4]
            path = os.path.join(work, 'kodi.sock')
            self.kodi = phone.Kodi(stand_in, path)
            self.socket = socket.create_server(('0.0.0.0', 8420), backlog=64)
            code = ('import os,sys; os.dup2(%d, 3); os.set_inheritable(3, True); os.environ["LISTEN_FDS"]="1"; os.execv(sys.argv[1], sys.argv[1:])'
                    % self.socket.fileno())
            # (it ends without a look at what it did not free: what it has says so, with little of what it freed kept aside)
            env = {**os.environ, 'ASAN_OPTIONS': 'quarantine_size_mb=4:thread_local_quarantine_size_kb=64'}
            self.p = subprocess.Popen([sys.executable, '-c', code, program, path, page, os.path.join(work, 'nobody.sock')],
                                      pass_fds=[self.socket.fileno()], stderr=subprocess.PIPE, env=env)
        else:
            self.p = subprocess.Popen([args[0], '9090', '8080', '8081'], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE)
            self.p.stdout.readline()
            threading.Thread(target=collections.deque, args=(self.p.stdout, 0), daemon=True).start()
        self.reads = threading.Thread(target=self.read, daemon=True)
        self.reads.start()
        time.sleep(0.5)

    def read(self):
        reported = False
        for line in self.p.stderr:
            reported = reported or b'runtime error' in line or b'ERROR: ' in line and b'Sanitizer' in line
            if reported and len(self.log) < 200:
                self.log.append(line.decode('utf-8', 'replace').rstrip())

    def memory(self):
        with open('/proc/%d/status' % self.p.pid) as f:
            return int(re.search(r'VmRSS:\s+(\d+)', f.read())[1]) >> 10

    def end(self):
        if PORTER:
            self.kodi.quit() # (and it goes after it)
        else:
            self.p.stdin.write(b'quit\n')
            self.p.stdin.flush()
        try:
            code = self.p.wait(30)
        except subprocess.TimeoutExpired:
            code = None
            self.p.kill()
        self.reads.join(5)
        return code


def answer(port, data, until, seconds=10):
    """What a good one is told, and how long that took"""
    began, got = time.monotonic(), b''
    try:
        with socket.create_connection((TV, port), seconds) as s:
            s.sendall(data)
            while until not in got:
                s.settimeout(max(0.01, seconds - (time.monotonic() - began)))
                more = s.recv(65536)
                if not more:
                    break
                got += more
    except OSError as error:
        got += repr(error).encode()
    return got


def still_good(when):
    if PORTER:
        good = [(8420, head('GET / HTTP/1.1', 'Host: ' + address(8420), 'Connection: close'), b'</html>')]
    else:
        ping = b'{"jsonrpc":"2.0","method":"JSONRPC.Ping","id":7}'
        good = [(9090, ping, b'"id":7'), (8081, head('POST /jsonrpc HTTP/1.1', 'Host: ' + address(8081), 'Content-Type: application/json',
                                                     'Connection: close', 'Content-Length: %d' % len(ping)) + ping, b'"id":7')]
    for port, data, until in good:
        got = answer(port, data, until)
        check(until in got, 'a good one is not answered on %d, %s: %r' % (port, when, got[:200]))


server = Server()
still_good('before')
KINDS = (of_porter,) if PORTER else (socket_of_kodi, socket_of_kodi, plain_of_kodi, web_of_kodi)
held, last, most, soon, sent, answered = [], collections.deque(maxlen=64), 0, 0, 0, 0
others = [b''.join(kind()[1]) for kind in KINDS for _ in range(10)]
for n in range(rounds):
    port, parts = pick.choice(KINDS)()
    for _ in range(pick.choice((0, 1, 1, 1, 2, 3, 6))):
        one = pick.randrange(len(parts))
        parts[one] = change(parts[one], others)
    data = b''.join(parts)[:pick.choice((1 << 16, 1 << 16, 1 << 23))]
    others[pick.randrange(len(others))] = data[:4096]
    last.append((port, data[:1 << 16]))
    s = socket.socket()
    s.settimeout(3)
    try:
        s.bind(('192.168.77.%d' % pick.randrange(10, 23), 0))
        s.setsockopt(socket.IPPROTO_TCP, socket.TCP_NODELAY, 1)
        s.connect((TV, port))
        cuts = sorted(pick.randrange(len(data) + 1) for _ in range(pick.choice((0, 0, 1, 2, 5))))
        for a, b in zip([0] + cuts, cuts + [len(data)]):
            s.sendall(data[a:b])
            if not pick.randrange(4):
                time.sleep(0.001)
        sent += len(data)
        if not pick.randrange(4):
            s.shutdown(socket.SHUT_WR)
        if not pick.randrange(3):
            s.settimeout(0.03)
            answered += bool(s.recv(4096))
    except OSError:
        pass
    held.append(s)
    while len(held) > pick.randrange(12):
        s = held.pop(pick.randrange(len(held)))
        if pick.randrange(2): # (without a word)
            s.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack('ii', 1, 0))
        s.close()
    if server.p.poll() is not None:
        break
    if n % 500 == 499:
        still_good('after %d' % (n + 1))
        most = max(most, server.memory())
        if n < max(5000, rounds / 4):
            soon = most
for s in held:
    s.close()
alive = server.p.poll() is None
check(alive, 'it ended by itself after %d' % (n + 1))
if alive:
    still_good('at the end')
    most = max(most, server.memory())
    code = server.end()
    check(code == 0, 'it did not end well: %s' % code)
check(not server.log, 'a report of the sanitizers')
check(most < 700, 'it has %d MB' % most) # (the sanitizers keep 256 MB of what was freed)
check(not PORTER or most - soon < 16, 'it takes more and more: %d MB, and then %d' % (soon, most))
check(rounds < 500 or answered > rounds / 50, 'hardly any was answered: %d of %d' % (answered, rounds))
for line in server.log:
    print(line)
if failed:
    with open(os.path.join(args[3] if PORTER else os.path.dirname(args[0]), 'wire-%d.bin' % seed), 'wb') as f:
        for port, data in last:
            f.write(struct.pack('<HI', port, len(data)) + data)
    print('the last ones are in %s' % f.name)
print('%d rounds, seed %d: %d MB sent, %d answered of those that were listened to, %d MB at most' % (n + 1, seed, sent >> 20, answered, most))
print('%s: %d failed of %d checks' % ('FAILED' if failed else 'PASSED', failed, checks))
sys.stdout.flush()
os._exit(bool(failed))
