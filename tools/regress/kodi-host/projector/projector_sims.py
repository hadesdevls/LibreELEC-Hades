#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""projector_sims.py: a small TCP server on this machine for each protocol of a projector (JVC D-ILA, Sony ADCP, Sony SDCP and
Epson ESC/VP.net), for projector_link_test.py, projector_panel_test.py and projector_control_test.py. Each does the
handshake of its protocol and answers the commands that Hades sends, as their public descriptions give them; what it
receives is kept. Nothing leaves the host.
"""
import hashlib
import socket
import struct
import threading
import time

FAILS = 0
CHECKS = 0
JVC_UNIT = b'\x89\x01'


# (3.0) what somebody who answers in the place of a projector could say: orders of the texts of Kodi, the codes of a
# terminal, a right to left mark, UTF-8 that is none
NASTY = b'[COLOR red]X[/COLOR]$INFO[System.Time]{0}\x1b[2J\x07\xc3\x28\xe2\x80\xae\x7f\\'


def shown_safely(text, most):
    """only printable ASCII, nothing that a text of Kodi takes for an order, and no longer than that"""
    return len(text) <= most and all(' ' <= c <= '~' and c not in '[]{}$' for c in text)


def check(cond, what):
    global FAILS, CHECKS
    CHECKS += 1
    if cond:
        print('ok: ' + what)
    else:
        FAILS += 1
        print('FAIL: ' + what)


def sha(text):
    return hashlib.sha256(text.encode()).hexdigest()


class Sim(threading.Thread):
    """A projector: a server that handles each connection with handle(conn, index)"""

    def __init__(self, **opts):
        super().__init__(daemon=True)
        self.opts = opts
        self.server = socket.socket(socket.AF_INET, socket.SOCK_STREAM)
        self.server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.server.bind((opts.get('host', '127.0.0.1'), opts.get('port', 0)))
        self.server.listen(4)
        self.server.settimeout(0.2)
        self.host, self.port = self.server.getsockname()
        self.received = []  # every byte received, connection after connection
        self.commands = []  # the commands understood
        self.connections = 0
        self.running = True
        self.start()

    def run(self):
        while self.running:
            try:
                conn, _ = self.server.accept()
            except socket.timeout:
                continue
            except OSError:
                return
            self.connections += 1
            conn.settimeout(3)
            try:
                self.handle(conn, self.connections)
            except (OSError, ValueError):
                pass
            finally:
                conn.close()
        self.server.close()

    def recv(self, conn, n):
        data = b''
        while len(data) < n:
            chunk = conn.recv(n - len(data))
            if not chunk:
                raise ValueError('closed')
            data += chunk
        self.received.append(data)
        return data

    def recv_until(self, conn, end):
        data = b''
        while not data.endswith(end):
            chunk = conn.recv(1)
            if not chunk:
                raise ValueError('closed')
            data += chunk
        self.received.append(data)
        return data

    def recv_quiet(self, conn, wait=0.3):
        """what comes within a moment (a field whose length the protocol does not give)"""
        conn.settimeout(wait)
        data = b''
        try:
            while True:
                chunk = conn.recv(256)
                if not chunk:
                    break
                data += chunk
        except socket.timeout:
            pass
        conn.settimeout(3)
        self.received.append(data)
        return data

    def stop(self):
        self.running = False
        self.join(2)

    def got(self):
        return b''.join(self.received)


class Jvc(Sim):
    # opts: auth = none | plain | hash | both (what the projector takes), password, busy, power ('1' on), lens_delay,
    # mute (no acknowledgement of operations), model
    def handle(self, conn, index):
        o = self.opts
        if o.get('busy'):
            conn.sendall(b'PJ_NG')
            return
        conn.sendall(b'PJ_OK')
        tries = 0
        while True:
            req = self.recv(conn, 5)
            if req != b'PJREQ':
                return
            rest = self.recv_quiet(conn)
            tries += 1
            auth = o.get('auth', 'none')
            pw = o.get('password', '')
            plain = b'_' + pw.encode().ljust(16, b'\0')
            hashed = b'_' + sha(pw + 'JVCKWPJ').encode()
            ok = (auth == 'none' or (auth in ('plain', 'both') and rest == plain) or
                  (auth in ('hash', 'both') and rest == hashed))
            self.commands.append(('auth', rest[:1] + (b'(plain)' if rest == plain else b'(hash)' if rest == hashed
                                                       else b'(none)' if not rest else b'(other)')))
            if ok:
                conn.sendall(b'PJACK')
                break
            conn.sendall(b'PJNAK')
            if tries >= 2:
                return
        self.serve(conn)

    def serve(self, conn):
        o = self.opts
        while True:
            line = self.recv_until(conn, b'\n')
            head, unit, body = line[:1], line[1:3], line[3:-1]
            if unit != JVC_UNIT:
                return
            code = body[:2].decode()
            if head == b'!':
                self.commands.append(('op', body.decode()))
                if o.get('mute'):
                    continue
                if body.startswith(b'IN') and o.get('lens_delay'):
                    time.sleep(o['lens_delay'])
                conn.sendall(b'\x06' + JVC_UNIT + body[:2] + b'\n')
            elif head == b'?':
                self.commands.append(('ref', body.decode()))
                conn.sendall(b'\x06' + JVC_UNIT + body[:2] + b'\n')
                value = {'PW': o.get('power', '1'), 'MD': 'ILAFPJ -- ' + o.get('model', 'B8A2')}.get(code, '0')
                conn.sendall(b'@' + JVC_UNIT + body[:2] + value.encode() + b'\n')


class Adcp(Sim):
    # opts: password (the projector's: '' NOKEY), power ('on'), refuse (picture modes refused), model, says {command:
    # the bytes that it answers, whatever they are}
    POSITIONS = ['1.85_1', '2.35_1', 'custom1', 'custom2', 'custom3', 'custom4', 'custom5']
    MODES = ['cinema_film1', 'cinema_film2', 'reference', 'tv', 'photo', 'game', 'brt_cinema', 'brt_tv', 'user',
             'user1', 'user2', 'user3']

    def handle(self, conn, index):
        o = self.opts
        pw = o.get('password', '')
        if not pw:
            conn.sendall(b'NOKEY\r\n')
        else:
            challenge = 'r4Nd0m%02d' % index
            conn.sendall(challenge.encode() + b'\r\n')
            answer = self.recv_until(conn, b'\r\n')[:-2].decode()
            if answer != sha(challenge + pw):
                self.commands.append(('auth', 'wrong'))
                conn.sendall(b'err_auth\r\n')
                return
            self.commands.append(('auth', 'ok'))
            conn.sendall(b'ok\r\n')
        line = self.recv_until(conn, b'\r\n')[:-2].decode()
        self.commands.append(('cmd', line))
        if line == 'power_status ?':
            reply = '"%s"' % o.get('power', 'on')
        elif line == 'modelname ?':
            reply = '"%s"' % o.get('model', 'VPL-XW5000')
        elif line.startswith('pic_pos_sel "'):
            reply = 'ok' if line[13:-1] in self.POSITIONS else 'err_val'
        elif line.startswith('picture_mode "'):
            mode = line[14:-1]
            reply = 'ok' if mode in self.MODES and mode not in o.get('refuse', ()) else 'err_val'
        else:
            reply = 'err_cmd'
        conn.sendall(o.get('says', {}).get(line, reply.encode()) + b'\r\n')


class Sdcp(Sim):
    # opts: community ('SONY'), power (3: on), refuse (presets refused), other_item (the answer names another
    # item), cut (only the first n bytes of the answer, then the connection closed), hold (... and kept open)
    def handle(self, conn, index):
        o = self.opts
        head = self.recv(conn, 10)
        data = self.recv(conn, head[9]) if head[9] else b''
        community = head[2:6].decode('latin-1')
        item = struct.unpack('>H', head[7:9])[0]
        action = head[6]
        self.commands.append(('req', action, item, data, community))

        def reply(ok, value):
            named = struct.pack('>H', item + 1) if o.get('other_item') else head[7:9]
            answer = b'\x02\x0a' + head[2:6] + bytes([1 if ok else 0]) + named + b'\x02' + struct.pack('>H', value)
            if o.get('cut'):
                conn.sendall(answer[:o['cut']])
                if o.get('hold'):
                    time.sleep(o['hold'])
                return
            conn.sendall(answer)
        if head[0] != 2 or head[1] != 0x0A:
            return
        if community != o.get('community', 'SONY'):
            reply(False, 0x0201)  # (the error the simulator gives for a wrong community: an assumption)
            return
        if action == 1 and item == 0x0102:
            reply(True, o.get('power', 3))
        elif action == 0 and item == 0x0066:
            value = struct.unpack('>H', data)[0]
            reply(value <= 4, 0 if value <= 4 else 0x0104)
        elif action == 0 and item == 0x0002:
            value = struct.unpack('>H', data)[0]
            ok = value <= 8 and value not in o.get('refuse', ())
            reply(ok, 0 if ok else 0x0103)
        else:
            reply(False, 0x0101)


class Epson(Sim):
    # opts: password (the projector's), power ('01'), refuse (CMODE codes refused), lens_delay
    def handle(self, conn, index):
        o = self.opts
        head = self.recv(conn, 16)
        if head[:10] != b'ESC/VP.net' or head[10] != 0x10 or head[11] != 3:
            return
        extra = self.recv(conn, 18 * head[15]) if head[15] else b''
        given = None
        if head[15] and extra[0] == 1:
            given = extra[2:18].rstrip(b'\0').decode()
        pw = o.get('password', '')
        status = 0x20
        if pw and given is None:
            status = 0x41
        elif pw and given != pw:
            status = 0x43
        self.commands.append(('connect', status, given))
        conn.sendall(b'ESC/VP.net\x10\x03\x00\x00' + bytes([status, 0]))
        if status == 0x20:
            self.serve(conn)

    def serve(self, conn):
        o = self.opts
        while True:
            line = self.recv_until(conn, b'\r')[:-1].decode()
            self.commands.append(('cmd', line))
            if line == 'PWR?':
                conn.sendall(('PWR=%s\r:' % o.get('power', '01')).encode())
            elif line.startswith('POPLP '):
                if o.get('lens_delay'):
                    time.sleep(o['lens_delay'])
                conn.sendall(b':' if 1 <= int(line[6:], 16) <= 10 else b'ERR\r:')
            elif line.startswith('CMODE '):
                conn.sendall(b'ERR\r:' if line[6:] in o.get('refuse', ()) else b':')
            else:
                conn.sendall(b'ERR\r:')

# What each model answers to, as JVC's documents of external commands list it (Table 4-18 of 2015, 2018 and 2025, 3-18
# of 2024; the values, the tables that ProjectorCommands.h names): written here from the documents, not from Hades.
# command: (what it says now, what it can be set to: None, it only says it)
def _of(codes):
    return tuple(codes.split())


JVC_OF_ALL = {
    'ISIL': ('0', _of('0 1 2 3')), 'INLL': ('1', _of('0 1')), 'INIP': ('0', _of('0 1')), 'IFLT': ('04D2', None),
    'PMLA': ('0000', None), 'IFIS': ('05', None), 'IFRH': ('0F00', None), 'IFRV': ('0870', None),
    'IFFV': ('095D', None), 'IFDC': ('2', None), 'IFSV': ('0120B1', None),
    'INM1': ('16:9      ', None), 'INM2': ('SCOPE 2.40', None), 'INM3': ('          ', None),
    'INM4': ('          ', None), 'INM5': ('          ', None)}
JVC_TEN = {'INM%s' % n: ('          ', None) for n in '6789A'}
# (the documents of 2015, 2018 and 2025; that of 2024 has none)
JVC_STEREO = {'IS3D': ('1', _of('0 1 3 4'))}
JVC_MODELS = {
    # DLA-NZ800 (document PJ14010001B)
    'B8A2': dict(JVC_OF_ALL, **JVC_TEN, **JVC_STEREO, **{
        'PMPM': ('0B', _of('00 01 03 04 0B 0C 0D 0E 0F 10 11 14 15 17 18 19 1B 1C 1D 1E')),
        'PMLP': ('2', _of('0 1 2')), 'PMCV': ('00A0', 'number'), 'PMDC': ('3', _of('0 1 2 3')), 'PMBK': ('0', _of('0 1')),
        'PMGT': ('15', _of('00 08 09 01 02 0A 0B 07 0C 15 16 04 05 06')),
        'PMGC': ('09', _of('01 02 05 06 07 08 09 0A 0B 0C 0D 0E 0F 14 15 17 04')),
        'PMCL': ('0C', _of('00 02 04 08 09 0C 15 14 0D 0E 0A 0B')),
        'PMPR': ('24', _of('26 00 25 01 02 03 04 06 08 0B 24 21 23 0E 0F 10 11')),
        'PMHL': ('0', _of('0 6 1 2 3 4 5')), 'PMHP': ('2', _of('1 2 3')), 'PMCT': ('0', _of('0 1 2 3 4')),
        'PMNM': ('1', _of('0 1')), 'PMNL': ('0', _of('0 6 1 2 3 4 5')), 'PMUS': ('1', _of('0 1')),
        'PMGM': ('1', _of('0 1 2')), 'PMCM': ('0', _of('0 3 4 5')), 'PMLL': ('0', _of('0 1')),
        'ISMA': ('2', _of('1 2')), 'INVS': ('0', _of('0 1 2 3 4')), 'IFXV': ('1', None), 'IFCM': ('9', None),
        'IFHR': ('2', None), 'IFLR': ('5', None), 'IFMC': ('03E8', None), 'IFMF': ('0190', None)}),
    # DLA-NZ500 (PJ14020001B): five memories, no e-shift, another graphic mode; no Film, no HDR10 among its modes
    'D8A2': dict(JVC_OF_ALL, **{
        'PMPM': ('01', _of('01 03 0B 0C 0D 0E 0F 14 15 17 18 1B')),
        'PMLP': ('1', _of('0 1 2')), 'PMCV': ('00DB', 'number'), 'PMDC': ('0', _of('0 1 2 3')), 'PMBK': ('0', _of('0 1')),
        'PMGT': ('00', _of('00 08 09 01 02 07 0C 15 16 04 05 06')),
        'PMGC': ('09', _of('01 02 05 06 07 08 09 0A 0B 0C 0D 14 15 17 04')),
        'PMCL': ('02', _of('00 02 04 08 09 0C 15 14 0A 0B')),
        'PMPR': ('26', _of('26 00 03 04 08 24 21 23 0E 0F 10 11')),
        'PMHL': ('0', _of('0 6 1 2 3 4 5')), 'PMHP': ('0', _of('1 2 3')), 'PMCT': ('0', _of('0 1 2 3 4')),
        'PMGM': ('2', _of('0 1 2')), 'PMCM': ('0', _of('0 3 4 5')), 'ISMA': ('2', _of('1 2')),
        'INVS': ('0', _of('0 1 2 3 4')), 'IFXV': ('0', None), 'IFCM': ('0', None), 'IFHR': ('0', None),
        'IFLR': ('0', None), 'IFMC': ('0000', None), 'IFMF': ('0000', None)}),
    # DLA-NX5 (PJ09020002B): a lamp, an aperture, no e-shift
    'A2B3': dict(JVC_OF_ALL, **JVC_TEN, **JVC_STEREO, **{
        'PMPM': ('04', _of('01 03 04 0C 0D 0E 0F 10 11 14')), 'PMLP': ('0', _of('0 1')), 'PMDI': ('1', _of('0 1 2')),
        'PMGT': ('0C', _of('00 08 09 01 02 0A 0B 07 0C 04 05 06')),
        'PMGC': ('15', _of('01 02 05 06 07 08 09 0A 0B 0C 0D 14 15 04')),
        'PMCL': ('0C', _of('00 02 04 08 09 0C 14 0B')), 'PMPR': ('0A', _of('00 03 04 08 0A 21 0E 0F 10 11 12 22')),
        'PMTM': ('1', _of('0 1')), 'PMGM': ('0', _of('0 1')), 'PMCM': ('0', _of('0 3 4 5')), 'PMLL': ('0', _of('0 1')),
        'ISMA': ('2', _of('1 2')), 'INVS': ('0', _of('0 1 2 3')), 'IFXV': ('1', None), 'IFCM': ('9', None),
        'IFHR': ('2', None), 'IFMC': ('03E8', None), 'IFMF': ('0190', None)}),
    # DLA-X550R (PJ06030001B): one digit for the gamma and the temperature, clear black, five memories
    'XHP1': dict(JVC_OF_ALL, **JVC_STEREO, **{
        'PMPM': ('01', _of('01 02 03 0C 0D 0E 0F 10 11')), 'PMLP': ('0', _of('0 1')), 'PMDI': ('2', _of('0 1 2')),
        'PMAN': ('1', _of('0 1 2')), 'PMGT': ('A', _of('0 1 2 3 7 4 5 6 A B')),
        'PMGC': ('00', _of('00 01 02 03 14 05 06 07 08 09 0A 0B 0C 0D 0E 0F 04')),
        'PMCL': ('2', _of('0 2 4 8 9 D E F A B C')),
        'PMPR': ('03', _of('00 03 04 06 08 0C 14 15 0E 0F 10 11 12 22')), 'PMUS': ('1', _of('0 1')),
        'PMCM': ('0', _of('0 3 4 5')), 'ISMA': ('2', _of('0 1 2 3')), 'INVS': ('0', _of('0 1 2')),
        'IFXV': ('1', None)}),
    # one that is in none of the four documents: it has things of its own, and what the four give alike
    'E9A1': dict(JVC_OF_ALL, **JVC_TEN, **{
        'PMPM': ('0B', _of('01 03 0B 77')), 'PMGC': ('09', _of('05 06 07 08 09 0A 0B 0C 0D 04')),
        'PMPR': ('0E', _of('08 0E 0F 10 11')), 'INVS': ('0', _of('0 1 2'))}),
}


class JvcOfManual(Jvc):
    """One that answers as the documents say: an acknowledgement once an operation is done, one at once and then the
    answer to a reference, and nothing at all to what it does not have, does not take, or while it is not on.
    opts: model; power; late {command: seconds}, the answer to a reference that comes late (somebody has its menu
    open), as many times as late_times; cut {command}, half an answer; other {command}, the answer to something else;
    silent {command}; refuse {command and value}; ignore {command and value}, acknowledged and not done; warm, seconds to warm up; gone {command}: the connection ends there;
    says {command: the bytes of its answer, whatever they are}"""

    def __init__(self, **opts):
        self.state = {k: v[0] for k, v in JVC_MODELS[opts['model']].items()}
        self.power = opts.get('power', '1')
        self.power_at = 0.0
        self.late_left = opts.get('late_times', 1)
        super().__init__(**opts)

    def power_now(self):
        if self.power in ('3', '2') and time.monotonic() >= self.power_at:
            self.power = '1' if self.power == '3' else '0'
        return self.power

    def serve(self, conn):
        o = self.opts
        table = JVC_MODELS[o['model']]
        conn.settimeout(20)
        while True:
            line = self.recv_until(conn, b'\n')
            head, unit, body = line[:1], line[1:3], line[3:-1].decode()
            if unit != JVC_UNIT:
                return
            ack = b'\x06' + JVC_UNIT + body[:2].encode() + b'\n'
            answer = b'@' + JVC_UNIT + body[:2].encode()
            self.commands.append(('op' if head == b'!' else 'ref', body))
            power = self.power_now()
            if head == b'!' and body in ('PW0', 'PW1'):
                if (body, power) in (('PW1', '0'), ('PW0', '1')):
                    self.power = '3' if body == 'PW1' else '2'
                    self.power_at = time.monotonic() + o.get('warm', 1.0)
                conn.sendall(ack)
                continue
            if head == b'?' and body == 'PW':
                conn.sendall(ack + answer + power.encode() + b'\n')
                continue
            if head == b'?' and body == 'MD':
                conn.sendall(ack + answer + b'ILAFPJ -- ' + o.get('says', {}).get('MD', o['model'].encode()) + b'\n')
                continue
            if power != '1':
                continue
            name, value = body[:4], body[4:]
            if name in o.get('gone', ()):
                return
            if name in o.get('silent', ()):
                continue
            if head == b'!':
                if name == 'INML' and value and int(value, 16) < (5 if o['model'] in ('D8A2', 'XHP1') else 10):
                    conn.sendall(ack)
                elif name[:3] == 'IN1' and name[3] in 'NFTWLRUD' and not value:
                    conn.sendall(ack)
                elif name in table and table[name][1] and body not in o.get('refuse', ()) and (
                        value in table[name][1] if table[name][1] != 'number' else len(value) == 4):
                    if body not in o.get('ignore', ()):
                        self.state[name] = value
                    conn.sendall(ack)
                continue
            if name not in table:
                continue
            whole = answer + o.get('says', {}).get(name, self.state[name].encode()) + b'\n'
            if name in o.get('cut', ()):
                conn.sendall(ack + whole[:-2])
                time.sleep(0.2)
                return
            if name in o.get('other', ()):
                conn.sendall(ack + b'@' + JVC_UNIT + b'ZZ0\n')
                continue
            conn.sendall(ack)
            if name in o.get('late', {}) and self.late_left > 0:
                self.late_left -= 1
                time.sleep(o['late'][name])
            conn.sendall(whole)


class EpsonOfManual(Epson):
    """What the guide of ESC/VP21 gives for all the models: PWR, LAMP?, LUMINANCE, CMODE; ERR to anything else.
    opts: also refuse_lines, that it answers ERR to; slow_power: it answers to PWR ON and PWR OFF that much later"""

    def __init__(self, **opts):
        self.state = {'CMODE': '06', 'LUMINANCE': '00', 'LAMP': '1234'}
        super().__init__(**opts)

    def serve(self, conn):
        o = self.opts
        while True:
            line = self.recv_until(conn, b'\r')[:-1].decode()
            self.commands.append(('cmd', line))
            power = o.get('power', '01')
            name, _, value = line.partition(' ')
            if line in o.get('refuse_lines', ()):
                conn.sendall(b'ERR\r:')
            elif line == 'PWR?':
                conn.sendall(('PWR=%s\r:' % power).encode())
            elif line in ('PWR ON', 'PWR OFF'):
                o['power'] = '01' if line == 'PWR ON' else '04'
                time.sleep(o.get('slow_power', 0))
                conn.sendall(b':')
            elif power != '01' and line != 'LAMP?':
                conn.sendall(b'ERR\r:')
            elif line[-1:] == '?' and line[:-1] in self.state:
                conn.sendall(('%s=%s\r:' % (line[:-1], self.state[line[:-1]])).encode())
            elif name in ('CMODE', 'LUMINANCE') and value:
                self.state[name] = value
                conn.sendall(b':')
            else:
                conn.sendall(b'ERR\r:')


def free_port():
    s = socket.socket()
    s.bind(('127.0.0.1', 0))
    port = s.getsockname()[1]
    s.close()
    return port
