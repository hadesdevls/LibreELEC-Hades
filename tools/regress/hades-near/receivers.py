# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Receivers that are not there, for receivers_test.py: each brand answers as its published protocol says, at its own port,
# in a network that only this test is in. Each one keeps what it was sent.
import socket
import struct
import threading
import time

TRUEHD = 'on truehd-atmos 48000'


def eiscp(text):
    data = text.encode('latin-1')
    return b'ISCP' + struct.pack('>IIB3x', 16, len(data), 1) + data


def page(body, more='', kind='text/xml'):
    return ('HTTP/1.1 200 OK\r\nCONTENT-TYPE: %s\r\nCONTENT-LENGTH: %d\r\n%s\r\n%s' % (kind, len(body.encode()), more, body)).encode()


DENON = {b'PW?': b'PWON\r', b'MS?': b'MSDOLBY ATMOS\r', b'SYSDA ?': b'SYSDA Atmos/TrueHD\r', b'SYSMI ?': b'SYSMI Dolby Atmos\r', b'SSINFAISFSV ?': b'SSINFAISFSV 48K\r',
         b'OPINFINS ?': b'OPINFINS 22222222000000000000000000000000\r', b'OPINFASP ?': b'OPINFASP 22222222022000000000000000000000\r'}
ONKYO = {b'!1PWRQSTN': eiscp('!1PWR01\x1a\r\n'), b'!1IFAQSTN': eiscp('!1IFAHDMI 3,Dolby Atmos/Dolby TrueHD,48 kHz,7.1 ch,Dolby Atmos,5.1.4 ch,\x1a\r\n')}
ANTHEM = {b'Z1POW?': b'Z1POW1;', b'Z1AIF?': b'Z1AIF6;', b'Z1AIC?': b'Z1AIC6;', b'Z1SRT?': b'Z1SRT48;', b'Z1ALM?': b'Z1ALM14;'}
ARCAM = {0x00: b'\x01', 0x43: b'\x16\x1c', 0x44: b'\x02', 0x10: b'\x01', 0x11: b'\x06'}
YAMAHA = page('{"response_code":0,"audio":{"error":0,"format":"Dolby Atmos/TrueHD","fs":"48 kHz"}}', kind='application/json')
SONOS = page('<s:Envelope><s:Body><u:GetZoneInfoResponse><SerialNumber>1</SerialNumber><HTAudioIn>118751293</HTAudioIn></u:GetZoneInfoResponse></s:Body></s:Envelope>')


class Receiver:
    """listens at address:port; talk(connection, self) is what it does with each one that comes"""

    def __init__(self, address, port, talk):
        self.asked = []
        self.ended = []
        self.talk = talk
        self.socket = socket.socket()
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.socket.bind((address, port))
        self.socket.listen(8)
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                one, who = self.socket.accept()
            except OSError:
                return
            threading.Thread(target=self.one, args=(one,), daemon=True).start()

    def one(self, one):
        try:
            self.talk(one, self)
        except OSError:
            pass
        self.ended.append(time.monotonic())
        one.close()

    def close(self):
        try:
            self.socket.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.socket.close()


def until_gone(one):
    try:
        one.settimeout(10)
        while one.recv(4096):
            pass
    except OSError:
        pass


def lines(answers, end, cut=lambda data: data):
    def talk(one, me):
        have = b''
        while True:
            more = one.recv(4096)
            if not more:
                return
            have += more
            while end in have:
                line, have = have.split(end, 1)
                me.asked.append(line)
                if line in answers:
                    one.sendall(cut(answers[line]))
    return talk


def onkyo(answers):
    def talk(one, me):
        have = b''
        while True:
            more = one.recv(4096)
            if not more:
                return
            have += more
            while len(have) >= 16 and len(have) >= 16 + struct.unpack('>I', have[8:12])[0]:
                size = struct.unpack('>I', have[8:12])[0]
                line, have = have[16:16 + size].rstrip(b'\r\n'), have[16 + size:]
                me.asked.append(line)
                if line in answers:
                    one.sendall(answers[line])
    return talk


def arcam(answers):
    def talk(one, me):
        have = b''
        while True:
            more = one.recv(4096)
            if not more:
                return
            have += more
            while len(have) >= 6:
                ask, have = have[:6], have[6:]
                me.asked.append(ask)
                value = answers.get(ask[2])
                one.sendall(b'\x21\x01' + ask[2:3] + (b'\x85\x00' if value is None else b'\x00' + bytes([len(value)]) + value) + b'\x0d')
    return talk


def http(answer, stays=False):
    def talk(one, me):
        have = b''
        while b'\r\n\r\n' not in have:
            more = one.recv(4096)
            if not more:
                return
            have += more
        head, body = have.split(b'\r\n\r\n', 1)
        size = 0
        for line in head.split(b'\r\n'):
            if line.lower().startswith(b'content-length:'):
                size = int(line.split(b':')[1])
        while len(body) < size:
            body += one.recv(4096)
        me.asked.append(head + b'\r\n\r\n' + body)
        one.sendall(answer(head) if callable(answer) else answer)
        if stays:
            until_gone(one)
    return talk


BRANDS = {
    'denon': (23, lambda: lines(DENON, b'\r')),
    'onkyo': (60128, lambda: onkyo(ONKYO)),
    'yamaha': (80, lambda: http(YAMAHA)),
    'sonos': (1400, lambda: http(SONOS)),
    'anthem': (14999, lambda: lines(ANTHEM, b';')),
    'arcam': (50000, lambda: arcam(ARCAM)),
}


class Ssdp:
    """answers a question to all, from its address: what(kind asked for) is what it says, or None"""

    def __init__(self, address, what):
        self.address, self.what, self.asked, self.closed = address, what, [], False
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.socket.bind(('239.255.255.250', 1900))
        # (IP_MULTICAST_ALL: only what comes in where it is, and not what any other of this PC is in)
        self.socket.setsockopt(socket.IPPROTO_IP, 49, 0)
        self.socket.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton('239.255.255.250') + socket.inet_aton(address))
        self.out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.out.bind((address, 0))
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                data, who = self.socket.recvfrom(4096)
            except OSError:
                return
            self.asked.append((data, who))
            said = self.what(data)
            if said and not self.closed:
                self.out.sendto(said, who)

    def close(self):
        self.closed = True
        self.socket.close()
        self.out.close()


class Broadcast:
    """an Onkyo, that answers eISCP's question to all"""

    def __init__(self, address, wide, name, kind=b'!xECNQSTN'):
        self.asked, self.closed = [], False
        self.name, self.kind = name, kind
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        self.socket.bind((wide, 60128))
        self.out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.out.bind((address, 0))
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                data, who = self.socket.recvfrom(4096)
            except OSError:
                return
            self.asked.append((data, who))
            if data[16:].rstrip(b'\r\n') == self.kind and not self.closed:
                self.out.sendto(eiscp('!1ECN%s/60128/DX/0009B0AABBCC\x19\r\n' % self.name), who)

    def close(self):
        self.closed = True
        self.socket.close()
        self.out.close()
