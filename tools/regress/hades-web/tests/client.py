#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A client of docs/phone-protocol.md, as an app for a phone would be, without its screens: it finds Hades in the network, is
# let in, keeps the key, gives orders, takes the files of the page with their SHA-256, comes back after a silence and
# knows when it was taken off. client_test.py takes it through all of that against the bench; and against a real one:
#   client.py find
#   client.py <file for its key> walk [<address:port> [<code of the TV>]] [silence=<seconds>] [page=<folder>] [out]
# walk does everything and says each step; at "let me in", somebody has to say yes at the TV. "out": at the end it waits to be
# taken off at the TV. The protocol itself is in phone.py.
import hashlib
import json
import os
import socket
import struct
import sys
import time
import zlib

import phone as P
from phone import Http, InvalidTag, Phone, Refused, X25519PrivateKey

VERSION = '0.1'
SERVICE = '_hades._tcp.local'
CONNECTION = (OSError, P.http.client.HTTPException, AssertionError)


# --------------------------------------------------------------------------------------------- finding it (DNS-SD)
def query(name, kind):
    labels = b''.join(bytes([len(x.encode())]) + x.encode() for x in name) + b'\0'
    # (with the bit that asks for an answer to who asks alone)
    return struct.pack('>6H', 0, 0, 1, 0, 0, 0) + labels + struct.pack('>2H', kind, 0x8001)


def name_at(packet, at):
    """The labels of a name, and where it ends. What points forward or goes round is no name"""
    labels, end, before = [], None, at
    while True:
        size = packet[at]
        if size == 0:
            return tuple(labels), at + 1 if end is None else end
        if size >= 0xC0:
            to = (size & 0x3F) << 8 | packet[at + 1]
            if to >= before:
                raise ValueError('a name that goes round')
            end, at, before = at + 2 if end is None else end, to, to
            continue
        if size > 63 or len(labels) > 32:
            raise ValueError('a label')
        labels.append(packet[at + 1:at + 1 + size].decode())
        at += 1 + size


def records(packet):
    """(name, type, what it says) of each record of an answer; nothing of a packet that is not one"""
    out = []
    try:
        _, flags, questions, *counts = struct.unpack('>6H', packet[:12])
        at = 12
        if not flags & 0x8000 or sum(counts) > 200:
            return []
        for _ in range(questions):
            at = name_at(packet, at)[1] + 4
        for _ in range(sum(counts)):
            name, at = name_at(packet, at)
            kind, _, _, size = struct.unpack('>2HIH', packet[at:at + 10])
            at += 10
            data = packet[at:at + size]
            if len(data) != size:
                return []
            if kind == 12:
                out.append((name, kind, name_at(packet, at)[0]))
            elif kind == 33:
                out.append((name, kind, (name_at(packet, at + 6)[0], struct.unpack('>H', data[4:6])[0])))
            elif kind == 1 and size == 4:
                out.append((name, kind, socket.inet_ntoa(data)))
            elif kind == 16:
                out.append((name, kind, data))
            at += size
    except (IndexError, ValueError, struct.error):
        return []
    return out


def find(seconds=3, by=None):
    """[{name, address, port, said}] of those that say that they are a Hades. by: the address of the network to look in"""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    if by:
        s.setsockopt(socket.IPPROTO_IP, socket.IP_MULTICAST_IF, socket.inet_aton(by))
        s.bind((by, 0))
    service = tuple(SERVICE.split('.'))
    known, asked, end, again = {}, set(), time.monotonic() + seconds, 0

    def ask(name, kind):
        if (name, kind) not in asked:
            asked.add((name, kind))
            s.sendto(query(name, kind), ('224.0.0.251', 5353))

    def there():
        out = []
        for one in known.get((service, 12), ()):
            for host, port in known.get((one, 33), ()):
                for address in known.get((host, 1), ()):
                    out.append(dict(name=one[0], address=address, port=port, said=sorted(known.get((one, 16), ()))))
        return sorted(out, key=lambda x: (x['name'], x['address']))

    while (now := time.monotonic()) < end:
        if now >= again: # (a packet of the network can be lost)
            asked.clear()
            again = now + 1
            ask(service, 12)
        for one in known.get((service, 12), ()):
            if one[-3:] == service:
                ask(one, 33) if (one, 33) not in known else [ask(host, 1) for host, _ in known[(one, 33)] if (host, 1) not in known]
        s.settimeout(0.2)
        try:
            packet = s.recv(9000)
        except (socket.timeout, TimeoutError):
            continue
        for name, kind, said in records(packet):
            if len(known) < 500:
                known.setdefault((name, kind), set()).add(said)
    s.close()
    return there()


# --------------------------------------------------------------------------------------------- what an app does
class NotIt(Exception):
    """It is not the player that let this phone in"""


class Client:
    def __init__(self, keep):
        self.keep, self.kept, self.phone, self.can = keep, {}, None, {}
        if os.path.exists(keep):
            self.kept = json.load(open(keep, encoding='utf-8'))

    def save(self):
        # (its own key and that of the player: nobody else reads it)
        fd = os.open(self.keep + '.new', os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
        with open(fd, 'w', encoding='utf-8') as f:
            json.dump(self.kept, f)
        os.replace(self.keep + '.new', self.keep)

    def is_in(self):
        return 'player' in self.kept

    def forget(self):
        self.kept.pop('player', None)
        self.save()

    def made(self, address, port):
        p = Phone(Http(address, port), self.kept.get('name', 'A client'))
        if 'own' in self.kept:
            p.own = X25519PrivateKey.from_private_bytes(bytes.fromhex(self.kept['own']))
        p.kodi = bytes.fromhex(self.kept['player']) if self.is_in() else None
        return p

    def pair(self, address, port, code=None, name='A client', show=print):
        """The permission that it was given, or none. code: the 16 bytes of the QR code; show: gets the six digits"""
        self.kept['name'] = name
        p = self.phone = self.made(address, port)
        p.meet(code)
        show(p.compare())
        try:
            level = p.wait_in(130)
        except Refused:
            # (somebody answered before this listened, and that session is over: a hello says what the answer was)
            level = self.is_known(p)
        if level is None:
            return None
        self.kept.update(own=p.own.private_bytes(P.Encoding.Raw, P.PrivateFormat.Raw, P.NoEncryption()).hex(), player=p.kodi.hex(),
                         address=address, port=port)
        self.save()
        return level

    @staticmethod
    def is_known(p):
        p.kodi = p.found
        try:
            p.hello()
            p.listen()
            return p.told(10)['me']['level']
        except Refused:
            return None

    def connect(self, others=()):
        """In touch: with the last address that worked, or with one of the others. The first thing that it is told"""
        last = None
        for address, port in [(self.kept['address'], self.kept['port']), *others]:
            p = self.made(address, port)
            try:
                p.hello()
                p.listen()
                told = p.told(10)
            except (InvalidTag, ValueError, IndexError): # (it does not open, or it is nothing of this protocol)
                last = NotIt(address)
                continue
            except CONNECTION as error:
                last = error
                continue
            except Refused as error:
                # (nobody signs it: a reason to look further, and not to forget the key)
                last = error
                continue
            if told:
                self.phone = p
                if (address, port) != (self.kept['address'], self.kept['port']):
                    self.kept.update(address=address, port=port)
                    self.save()
                return told
        raise last or ConnectionError('it said nothing')

    def order(self, op, arg=None):
        """What came of it. A session that was forgotten meanwhile is begun again, once"""
        try:
            return self.phone.order(op, arg, seconds=15)
        except Refused as error:
            if str(error) != 'session':
                raise
        self.connect()
        return self.phone.order(op, arg, seconds=15)

    def told(self, seconds):
        """The next thing that it is told (None: nothing came, False: the connection ended), and what it means for the key"""
        if not self.phone.stream:
            return self.connect() # (what was said meanwhile is not known: another session, that is told all)
        told = self.phone.told(seconds)
        if told and told.get('bye') in ('removed', 'ended', 'left'):
            self.forget()
        return told

    def understands(self):
        """What this Hades can do: its orders; those of 3.0 where it does not know the question"""
        try:
            said = self.order('app', (VERSION, ''))
        except Refused as error:
            if str(error) != 'form':
                raise
            return None
        self.can = json.loads(said)
        return self.can

    def page(self, folder):
        """The files of the page that are not in the folder yet, each one checked. (how many there are, how many came)"""
        listed, came = json.loads(self.order('pagefiles')), 0
        for number, (name, size, packed, summed) in enumerate(listed['files']):
            path = os.path.join(folder, name)
            if os.path.exists(path) and hashlib.sha256(open(path, 'rb').read()).hexdigest() == summed:
                continue
            data = self.order('pagefile', number)
            if not isinstance(data, bytes):
                raise ValueError('%s: %s' % (name, data))
            unzip = zlib.decompressobj(31)
            whole = unzip.decompress(data, size + 1)
            if len(data) != packed or len(whole) != size or hashlib.sha256(whole).hexdigest() != summed:
                raise ValueError(name + ' is not what the list says')
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path + '.new', 'wb') as f:
                f.write(whole)
            os.replace(path + '.new', path)
            came += 1
        return len(listed['files']), came

    def close(self):
        if self.phone and self.phone.stream:
            self.phone.stream.close()
            self.phone.stream = None


# --------------------------------------------------------------------------------------------- against a real one
def walk(keep, args):
    of = dict(a.split('=', 1) for a in args if '=' in a)
    plain = [a for a in args if '=' not in a and a != 'out']
    step = lambda *what: print('%7.1f' % (time.monotonic() - began), *what, flush=True)
    began = time.monotonic()
    found = find(3, of.get('by'))
    step('found', found)
    c = Client(keep)
    if plain:
        address, _, port = plain[0].partition(':')
        port = int(port or 8420)
    elif found:
        address, port = found[0]['address'], found[0]['port']
    if not c.is_in():
        code = P.base64url(plain[1]) if len(plain) > 1 else None
        level = c.pair(address, port, code, 'A client of the bench', lambda digits: step('let me in: the TV shows', digits))
        step('let in with level', level)
        if level is None:
            return 1
    told = c.connect([(x['address'], x['port']) for x in found])
    step('told', sorted(told), json.dumps(told.get('now')), json.dumps(told.get('me')), json.dumps(told.get('tv')))
    can = c.understands()
    step('protocol', can and can['protocol'], 'orders', can and len(can['orders']), 'page', can and can.get('page'), 'app', can and can.get('app'))
    if can:
        folder = of.get('page') or keep + '.page'
        t0 = time.monotonic()
        step('page: files, came', c.page(folder), '%.2f s' % (time.monotonic() - t0), 'again', c.page(folder))
        step('wake', c.order('wake'))
        step('watch', c.order('watch', 'now,vol'))
    for op, arg in (('volumeby', -1), ('volumeby', 1), ('down', None), ('up', None)):
        step(op, c.order(op, arg))
    c.close()
    silence = float(of.get('silence', 0))
    step('silent for', silence, 's')
    time.sleep(silence)
    step('an order after it:', c.order('volumeby', 1))
    step('told', sorted(c.phone.state))
    if 'out' in args:
        step('take me off')
        while (told := c.told(60)) is not None and 'bye' not in told:
            pass
        step('bye', told and told.get('bye'), 'key kept:', c.is_in())
        try:
            Client.connect(c) if c.is_in() else c.phone.hello()
            step('IT IS STILL IN')
            return 1
        except Refused as error:
            step('refused:', error)
    return 0


if __name__ == '__main__':
    if sys.argv[1:2] == ['find']:
        print(json.dumps(find(3, *sys.argv[2:3]), ensure_ascii=False, indent=1, default=repr))
    else:
        sys.exit(walk(sys.argv[1], sys.argv[3:]))
