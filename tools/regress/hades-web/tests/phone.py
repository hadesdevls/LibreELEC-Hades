# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A phone for the tests of the page for a phone: the protocol of xbmc/network/hadesweb/Channel.h written again from its
# description and from the Noise Protocol Framework (revision 34), with the cryptography of python3-cryptography, so
# that what Kodi does is checked against another reading of it and not against itself. It reaches Kodi's channel through
# the porter (Http) or in its place (Line).
import base64
import hashlib
import hmac
import http.client
import json
import os
import select
import socket
import struct
import subprocess
import threading
import time

from cryptography.exceptions import InvalidTag
from cryptography.hazmat.primitives.asymmetric.x25519 import X25519PrivateKey, X25519PublicKey
from cryptography.hazmat.primitives.ciphers.aead import ChaCha20Poly1305
from cryptography.hazmat.primitives.serialization import Encoding, NoEncryption, PrivateFormat, PublicFormat

OPS = dict(up=1, down=2, left=3, right=4, ok=5, back=6, home=7, options=8, info=9, playpause=16, stop=17, seekby=18, seekto=19,
           chapter=20, volumeby=32, volumeto=33, mute=34, text=48, textdone=49, app=50, pagefiles=51, pagefile=52, wake=53, watch=54,
           cover=64, more=65, upload=66, pauseto=21, moreof=67, live=216)
NUMBERS = {18, 19, 20, 21, 32, 33, 52, 67, 84, 85, 87, 96, 97, 98, 99, 101, 103, 104, 105, 106, 113, 114, 115, 116, 117, 118, 119, 120, 123, 125, 128, 129, 133,
           134, 135, 136, 140, 141, 143, 145, 148, 161, 163, 167, 177, 179, 180, 191, 193, 194, 216, 217, 23, 25, 26, 29, 36, 37, 39, 223, 224, 239}
TEXTS = {48, 49, 54, 121, 122, 153, 175, 185, 203, 204, 213, 214, 215, 35, 38, 222, 225}
NAMED = {22, 50, 80, 81, 82, 83, 102, 124, 130, 131, 146, 149, 150, 152, 154, 155, 156, 165, 166, 169, 170, 171, 173, 174, 178, 186,
         201, 202, 211, 212, 30, 31, 40, 221, 230, 231, 234, 235}  # (their argument: a name and a text)
PIECE = 32 * 1024


def raw(key):
    return key.public_bytes(Encoding.Raw, PublicFormat.Raw)


def dh(secret, pub):
    return secret.exchange(X25519PublicKey.from_public_bytes(pub))


def mac(key, *parts):
    return hmac.new(key, b''.join(parts), hashlib.sha256).digest()


def hkdf(chain, ikm, n):
    prk, out, last = mac(chain, ikm), [], b''
    for i in range(n):
        last = mac(prk, last, bytes([i + 1]))
        out.append(last)
    return out


def base64url(letters):
    """The secret of the code on the TV: its 22 letters"""
    return base64.urlsafe_b64decode(letters.partition('.')[0] + '==')


def nonce(n):
    return b'\0\0\0\0' + struct.pack('<Q', n)


class Noise:
    """The initiator's side of KK, XX and XXpsk0"""
    TOKENS = {'KK': ['e es ss', 'e ee se'], 'XX': ['e', 'e ee s es', 's se'], 'XXpsk0': ['psk e', 'e ee s es', 's se']}

    def __init__(self, pattern, own, prologue=b'hades-web 1', remote=None, psk=None):
        name = ('Noise_%s_25519_ChaChaPoly_SHA256' % pattern).encode()
        self.h = name.ljust(32, b'\0') if len(name) <= 32 else hashlib.sha256(name).digest()
        self.ck, self.k, self.n = self.h, None, 0
        self.tokens, self.own, self.rs, self.psk = [t.split() for t in self.TOKENS[pattern]], own, remote, psk
        self.withpsk = psk is not None
        self.mix_hash(prologue)
        if pattern == 'KK':
            self.mix_hash(raw(own.public_key()))
            self.mix_hash(remote)

    def mix_hash(self, data):
        self.h = hashlib.sha256(self.h + data).digest()

    def mix_key(self, ikm):
        self.ck, self.k = hkdf(self.ck, ikm, 2)
        self.n = 0

    def seal(self, plain):
        out = plain
        if self.k:
            out = ChaCha20Poly1305(self.k).encrypt(nonce(self.n), plain, self.h)
            self.n += 1
        self.mix_hash(out)
        return out

    def open(self, sealed):
        out = sealed
        if self.k:
            out = ChaCha20Poly1305(self.k).decrypt(nonce(self.n), sealed, self.h)
            self.n += 1
        self.mix_hash(sealed)
        return out

    def mix(self, token):
        if token == 'psk':
            self.ck, temp, self.k = hkdf(self.ck, self.psk, 3)
            self.mix_hash(temp)
            self.n = 0
        else:
            ours = self.e if token[0] == 'e' else self.own
            self.mix_key(dh(ours, self.re if token[1] == 'e' else self.rs))

    def write(self, payload=b''):
        out = b''
        for token in self.tokens.pop(0):
            if token == 'e':
                self.e = X25519PrivateKey.generate()
                out += raw(self.e.public_key())
                self.mix_hash(raw(self.e.public_key()))
                if self.withpsk:
                    self.mix_key(raw(self.e.public_key()))
            elif token == 's':
                out += self.seal(raw(self.own.public_key()))
            else:
                self.mix(token)
        return out + self.seal(payload)

    def read(self, message):
        for token in self.tokens.pop(0):
            if token == 'e':
                self.re, message = message[:32], message[32:]
                self.mix_hash(self.re)
                if self.withpsk:
                    self.mix_key(self.re)
            elif token == 's':
                self.rs, message = self.open(message[:48]), message[48:]
            else:
                self.mix(token)
        return self.open(message)

    def split(self):
        return hkdf(self.ck, b'', 2)


class Refused(Exception):
    WHY = {1: 'unknown', 2: 'closed', 3: 'busy', 4: 'form', 5: 'session', 6: 'full'}

    def __init__(self, why):
        super().__init__(self.WHY.get(why, str(why)))


class Line:
    """In the place of the porter: its end of Kodi's local socket"""

    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
        self.s.connect(path)
        self.next, self.got, self.lock = 0, {}, threading.Condition()
        self.closed = False
        threading.Thread(target=self.reads, daemon=True).start()

    def reads(self):
        while True:
            try:
                packet = self.s.recv(1 << 17)
            except OSError:
                packet = b''
            with self.lock:
                if not packet:
                    self.closed = True
                    self.lock.notify_all()
                    return
                self.got.setdefault(struct.unpack('<I', packet[1:5])[0], []).append((packet[0], packet[5:], time.monotonic()))
                self.lock.notify_all()

    def send(self, kind, data, exchange=None):
        with self.lock:
            if exchange is None:
                self.next += 1
                exchange = self.next
        self.s.send(struct.pack('<BI', kind, exchange) + data)
        return exchange

    def take(self, exchange, seconds=5):
        end = time.monotonic() + seconds
        with self.lock:
            while not self.got.get(exchange):
                left = end - time.monotonic()
                if left <= 0 or self.closed:
                    return None
                self.lock.wait(left)
            return self.got[exchange].pop(0)

    def call(self, box, seconds=5):
        answer = self.take(self.send(1, box), seconds)
        return answer[1] if answer and answer[0] == 1 else None

    def listen(self, box):
        return LineStream(self, self.send(2, box))

    def say(self, line):
        """A line of a key for home automation, and what comes back"""
        answer = self.take(self.send(4, line if isinstance(line, bytes) else line.encode()))
        return answer and answer[0] == 1 and answer[1].decode().rstrip('\n')


class LineStream:
    def __init__(self, line, exchange):
        self.line, self.exchange, self.ended = line, exchange, False

    def part(self, seconds=5):
        """The next part; None: nothing came; b'': it ended"""
        got = self.line.take(self.exchange, seconds)
        if got is None:
            return None
        if got[0] == 1:
            raise Refused(got[1][1])
        if got[0] == 3:
            self.ended = True
            return b''
        size = struct.unpack('<I', got[1][:4])[0]
        assert size == len(got[1]) - 4
        return got[1][4:]

    def close(self):
        self.line.send(3, b'', self.exchange)


class Http:
    """Through the porter"""
    KIND = 'application/x-hades-box'

    def __init__(self, host, port, name=None):
        self.host, self.port, self.name = host, port, name or '%s:%d' % (host, port)

    def headers(self):
        return {'Host': self.name, 'Origin': 'http://' + self.name, 'Content-Type': self.KIND}

    def call(self, box, seconds=5):
        c = http.client.HTTPConnection(self.host, self.port, timeout=seconds)
        c.request('POST', '/k', box, self.headers())
        r = c.getresponse()
        body = r.read()
        c.close()
        assert r.status == 200, r.status
        return body

    def listen(self, box):
        return HttpStream(self, box)


class HttpStream:
    def __init__(self, http_, box):
        self.c = http.client.HTTPConnection(http_.host, http_.port, timeout=30)
        self.c.request('POST', '/s', box, http_.headers())
        self.sock = self.c.sock
        self.r = self.c.getresponse()
        self.buffer, self.ended = b'', False
        assert self.r.status == 200, self.r.status
        # (one that is refused is an answer as any other)
        self.whole = not self.r.chunked
        if self.whole:
            self.buffer = self.r.read()
            return
        # (http.client reads no more after a wait that ended with nothing, and that is what most of them are)
        self.sock.settimeout(0)
        self.raw, self.left = bytes(self.r.fp.peek()), 0

    def more(self, seconds):
        """What came, out of its chunks; b'' at the end"""
        end = time.monotonic() + seconds
        while not self.whole:
            if self.left:
                out, self.raw = self.raw[:self.left], self.raw[self.left:]
                self.left -= len(out)
                if out:
                    return out
            elif b'\r\n' in self.raw[2:]:
                # (the end of the chunk before it, if there was one)
                size, self.raw = self.raw.lstrip(b'\r\n').split(b'\r\n', 1)
                self.left = int(size, 16)
                if not self.left:
                    return b''
                continue
            self.sock.settimeout(max(0.01, end - time.monotonic()))
            try:
                got = self.sock.recv(1 << 16)
            except ConnectionError:
                got = b''
            if not got:
                break
            self.raw += got
        return b''

    def part(self, seconds=5):
        end = time.monotonic() + seconds
        while True:
            if len(self.buffer) >= 2 and self.buffer[0] == 31:
                raise Refused(self.buffer[1])
            if len(self.buffer) >= 4:
                size = struct.unpack('<I', self.buffer[:4])[0]
                if len(self.buffer) >= 4 + size:
                    out, self.buffer = self.buffer[4:4 + size], self.buffer[4 + size:]
                    return out
            try:
                more = self.more(max(0.01, end - time.monotonic()))
            except TimeoutError:
                return None
            if not more:
                self.ended = True
                return b''
            self.buffer += more

    def close(self):
        self.sock.shutdown(socket.SHUT_RDWR)
        self.c.close()


class Phone:
    def __init__(self, way, name='A phone'):
        self.way, self.name = way, name
        self.own = X25519PrivateKey.generate()
        self.kodi = None
        self.stream = None
        self.state = {}
        self.clock = None

    @property
    def id(self):
        return hashlib.sha256(b'hades-web phone' + raw(self.own.public_key())).digest()[:16]

    def answer(self, box, kind):
        if box is None:
            raise Refused('nothing')
        if box[0] == 31:
            raise Refused(box[1])
        assert box[0] == kind, box[:4]
        return box[1:]

    def session(self, sid, keys):
        self.sid, (self.out, self.back) = sid, keys
        self.n, self.parts, self.answers = 0, 0, 0

    def seal(self, kind, message):
        plain = struct.pack('<H', len(message)) + message
        plain += b'\0' * (-len(plain) % 64)
        head = bytes([kind]) + self.sid
        box = head + struct.pack('<Q', self.n) + ChaCha20Poly1305(self.out).encrypt(nonce(self.n), plain, head)
        self.n += 1
        return box

    def opened(self, box, kind, way):
        n = struct.unpack('<Q', box[:8])[0]
        want = self.parts if way == 0 else (1 << 56) + self.answers
        assert n == want, 'the number of a message of Kodi: %x, %x expected' % (n, want)
        if way == 0:
            self.parts += 1
        else:
            self.answers += 1
        return ChaCha20Poly1305(self.back).decrypt(nonce(n), box[8:], bytes([kind]) + self.sid)

    # ------------------------------------------------------------------------- letting it in

    def meet(self, secret=None, name=None, tamper=None):
        """Up to the number that both show; tamper(turn, message) may change what is sent and received"""
        t = tamper or (lambda turn, m: m)
        noise = Noise('XXpsk0' if secret else 'XX', self.own, psk=mac(secret, b'hades-web code') if secret else None)
        back = self.answer(self.way.call(bytes([2 if secret else 3]) + t(0, noise.write())), 18)
        sid, message = back[:16], t(1, back[16:])
        noise.read(message)
        third = noise.write((self.name if name is None else name).encode() if not isinstance(name, bytes) else name)
        box = self.way.call(b'\x04' + sid + t(2, third))
        self.session(sid, noise.split())
        self.hash, self.found = noise.h, noise.rs
        said = self.opened(self.answer(box, 21), 21, 1)
        assert said[:1] == b'c'
        self.commitment = said[1:]

    def compare(self):
        mine = os.urandom(32)
        said = self.opened(self.answer(self.way.call(self.seal(5, b'\xF0' + mine)), 21), 21, 1)
        assert said[:1] == b'n'
        if mac(said[1:], b'hades-web commitment', self.hash) != self.commitment:
            raise ValueError('commitment')
        self.number = '%06d' % (struct.unpack('<Q', mac(self.hash, b'hades-web number', mine, said[1:])[:8])[0] % 1000000)
        self.listen()
        return self.number

    def wait_in(self, seconds=5):
        """The level that it was given; None: no"""
        while True:
            told = self.told(seconds)
            if not told:
                return None
            if 'in' in told:
                self.kodi = self.found
                return told['in']

    # ------------------------------------------------------------------------- once it is in

    def hello_box(self):
        self.noise = Noise('KK', self.own, prologue=b'hades-web 1' + self.id, remote=self.kodi)
        return b'\x01' + self.id + self.noise.write()

    def hello(self):
        back = self.answer(self.way.call(self.hello_box()), 17)
        assert self.noise.read(back[16:]) == b''
        self.session(back[:16], self.noise.split())

    def listen(self):
        self.stream = self.way.listen(self.seal(6, b''))
        return self.stream

    def told(self, seconds=5):
        """What it is told next, in its state too; None: nothing came; False: the stream ended"""
        box = self.stream.part(seconds)
        if box is None:
            return None
        if box == b'':
            return False
        told = json.loads(self.opened(box, 6, 0))
        self.clock = told.pop('clock', self.clock)
        self.state.update(told)
        return told

    def message(self, op, arg=None):
        code = OPS.get(op, op)
        m = bytes([code])
        if code in NUMBERS:
            m += struct.pack('<i', arg)
        elif code in TEXTS:
            m += arg if isinstance(arg, bytes) else arg.encode()
        elif code in NAMED:
            m += bytes([len(arg[0].encode())]) + arg[0].encode() + arg[1].encode()
        elif code == 66:
            m += struct.pack('<i', arg[0]) + arg[1]
        return m

    def result(self, box, n):
        said = self.opened(self.answer(box, 21), 21, 1)
        if said[:1] in (b'i', b'd'):
            assert struct.unpack('<Q', said[1:9])[0] == n
            self.more = said[:1] == b'd' and said[9] == 1
            return said[9:] if said[:1] == b'i' else said[10:]
        told = json.loads(said[1:])
        assert told['re'] == n
        return told['result']

    def order(self, op, arg=None, seconds=5, whole=True):
        """What came of it: a word, or what it gives (whole: with all that did not go in one packet)"""
        self.more = False
        box = self.seal(5, self.message(op, arg))
        got = self.result(self.way.call(box, seconds), self.n - 1)
        while whole and self.more:
            got += self.order('more', whole=False)
        return got

    def upload(self, data):
        """In pieces; what came of the last one"""
        said = None
        for at in range(0, len(data), PIECE):
            said = self.order('upload', (at, data[at:at + PIECE]))
        return said


def act(key, secret, action, when=None, word=None):
    """A line of who has a key for home automation"""
    of = '%s %d %s %s' % (key, time.time() if when is None else when, word or os.urandom(8).hex(), action)
    return '%s %s' % (of, mac(secret, of.encode()).hex())


class Kodi:
    """phone_stand_in"""

    def __init__(self, program, path, phones=None, env=None):
        self.path = path
        self.p = subprocess.Popen([program, path] + ([phones] if phones else []), stdin=subprocess.PIPE, stdout=subprocess.PIPE,
                                  text=True, bufsize=1, env=env)
        self.lines, self.cond = [], threading.Condition()
        self.all = []
        threading.Thread(target=self.reads, daemon=True).start()
        assert self.expect('ready') is not None

    def reads(self):
        for line in self.p.stdout:
            with self.cond:
                self.lines.append(line.rstrip('\n'))
                self.all.append(line.rstrip('\n'))
                self.cond.notify_all()
        with self.cond:
            self.lines.append(None)
            self.cond.notify_all()

    def expect(self, start, seconds=20):
        """The first line that begins so, taken off the ones that wait; None: it did not come"""
        end = time.monotonic() + seconds
        with self.cond:
            while True:
                for i, line in enumerate(self.lines):
                    if line is not None and line.startswith(start):
                        del self.lines[i]
                        return line[len(start):].strip()
                left = end - time.monotonic()
                if left <= 0 or None in self.lines:
                    return None
                self.cond.wait(left)

    def do(self, line):
        self.p.stdin.write(line + '\n')
        assert self.expect('.') is not None, line

    def do_at_once(self, *lines):
        """One after the other, without waiting for what comes of each"""
        self.p.stdin.write(''.join(line + '\n' for line in lines))
        for line in lines:
            assert self.expect('.') is not None, line

    def ask(self, line, start):
        self.p.stdin.write(line + '\n')
        got = self.expect(start)
        assert self.expect('.') is not None, line
        return got

    def window(self):
        return bytes.fromhex(self.ask('window', 'secret'))

    def quit(self):
        self.p.stdin.write('quit\n')
        return self.p.wait(10)
