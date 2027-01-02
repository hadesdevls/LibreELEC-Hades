# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Televisions that are not there, for televisions_test.py, vm_home.py and the page: each brand answers as its published protocol, or
# those who use it, say that it does, at its own port. Each one has a picture that is its own for each kind of signal, as
# theirs, and keeps what it was told. twist: what a test does to all that it sends, to have it say anything.
import base64
import ctypes
import hashlib
import json
import os
import re
import socket
import ssl
import struct
import subprocess
import threading
import time


def make_certificates(folder, count=3):
    """one for each television; the image has no program that makes them"""
    for n in range(count):
        subprocess.run(['openssl', 'req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', '%s/%d.key' % (folder, n), '-out', '%s/%d.crt' % (folder, n),
                        '-days', '9000', '-subj', '/CN=television %d' % n], check=True, stderr=subprocess.DEVNULL)


def pin_of(folder, n):
    with open('%s/%d.crt' % (folder, n)) as f:
        return hashlib.sha256(ssl.PEM_cert_to_DER_cert(f.read())).hexdigest()


ANY = ctypes.CFUNCTYPE(ctypes.c_int, ctypes.c_int, ctypes.c_void_p)(lambda good, store: 1)


def secure(folder, n, asks_who=False):
    context = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    context.load_cert_chain('%s/%d.crt' % (folder, n), '%s/%d.key' % (folder, n))
    if asks_who:
        # (Android TV takes whoever comes and then looks who it is, which the ssl module has no way to say)
        with open('/proc/self/maps') as f:
            library = next(line.split()[-1] for line in f if 'libssl' in line)
        context.verify_mode = ssl.CERT_OPTIONAL
        ctypes.CDLL(library).SSL_CTX_set_verify(ctypes.c_void_p(ctypes.cast(id(context) + 16, ctypes.POINTER(ctypes.c_void_p))[0]), 1, ANY)
        context.maximum_version = ssl.TLSVersion.TLSv1_2
    return context


class Server:
    """listens at address:port; talk(connection, self) is what it does with each one that comes"""

    def __init__(self, address, port, talk, context=None):
        self.talk, self.context = talk, context
        self.came = self.ended = 0
        self.open = set()
        self.socket = socket.socket()
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.socket.bind((address, port))
        self.socket.listen(8)
        threading.Thread(target=self.run, daemon=True).start()

    def run(self):
        while True:
            try:
                one, _ = self.socket.accept()
            except OSError:
                return
            self.came += 1
            threading.Thread(target=self.one, args=(one,), daemon=True).start()

    def one(self, one):
        self.open.add(one)
        try:
            one.settimeout(120)
            if self.context:
                self.open.discard(one)
                one = self.context.wrap_socket(one, server_side=True)
                self.open.add(one)
            self.talk(one)
        except (OSError, ValueError, struct.error, IndexError):
            pass
        self.open.discard(one)
        self.ended += 1
        try:
            one.close()
        except OSError:
            pass

    def hang_up(self):
        for one in list(self.open):
            try:
                one.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    def close(self):
        try:
            self.socket.shutdown(socket.SHUT_RDWR)
        except OSError:
            pass
        self.socket.close()
        self.hang_up()


def until_gone(one):
    while one.recv(4096):
        pass


def exactly(one, n):
    have = b''
    while len(have) < n:
        more = one.recv(n - len(have))
        if not more:
            raise OSError('gone')
        have += more
    return have


def head_of(one):
    have = b''
    while b'\r\n\r\n' not in have:
        more = one.recv(4096)
        if not more:
            raise OSError('gone')
        have += more
    head, _, rest = have.partition(b'\r\n\r\n')
    fields = {k.lower(): v.strip() for k, _, v in (line.partition(':') for line in head.decode().split('\r\n')[1:])}
    body = rest
    while len(body) < int(fields.get('content-length', 0)):
        body += exactly(one, 1)
    return head.decode().split('\r\n')[0], fields, body


class Television:
    def __init__(self, address, folder, n=0):
        self.address, self.folder, self.n = address, folder, n
        self.told = []      # what changed something in it, in order
        self.asked = []     # all that it was asked
        self.servers = []
        self.twist = None
        self.slow = 0
        self.power, self.input, self.volume, self.mute = True, 2, 12, False
        self.kind = 'sdr'

    def listen(self, port, talk, secured=False, asks_who=False):
        self.servers.append(Server(self.address, port, talk, secure(self.folder, self.n, asks_who) if secured else None))

    def send(self, one, data):
        if self.slow:
            time.sleep(self.slow)
        one.sendall(self.twist(data) if self.twist else data)

    def close(self):
        for s in self.servers:
            s.close()

    def hang_up(self):
        for s in self.servers:
            s.hang_up()

    def page(self, one, body, status='200 OK', more='', chunked=False):
        body = body if isinstance(body, bytes) else body.encode()
        if chunked:
            parts = b''.join(b'%x\r\n%s\r\n' % (len(body[i:i + 40]), body[i:i + 40]) for i in range(0, len(body), 40)) + b'0\r\n\r\n'
            self.send(one, ('HTTP/1.1 %s\r\nTransfer-Encoding: chunked\r\n%s\r\n' % (status, more)).encode() + parts)
        else:
            self.send(one, ('HTTP/1.1 %s\r\nContent-Type: application/json\r\nContent-Length: %d\r\n%s\r\n' % (status, len(body), more)).encode() + body)


# ---------------------------------------------------------------------------------------------------------------- LG webOS

def aes(key, data, how, iv=None, back=False):
    """(there is no AES in the standard library: the program that comes with the system, or a slow one of our own)"""
    return AES(key).ecb(data, back) if how == 'ecb' else AES(key).cbc(data, iv, back)


class AES:
    """FIPS 197, as it is written there: for a few blocks of a test"""
    S = None

    def __init__(self, key):
        if AES.S is None:
            p = q = 1
            box = [0] * 256
            while True:
                p = p ^ (p << 1) & 255 ^ (0x1b if p & 128 else 0)
                q ^= q << 1
                q ^= q << 2
                q ^= q << 4
                q &= 255
                q ^= 9 if q & 128 else 0
                box[p] = (q ^ (q << 1 | q >> 7) ^ (q << 2 | q >> 6) ^ (q << 3 | q >> 5) ^ (q << 4 | q >> 4)) & 255 ^ 0x63
                if p == 1:
                    break
            box[0] = 0x63
            AES.S = box
            AES.BACK = [box.index(i) for i in range(256)]
        w, r = [list(key[i:i + 4]) for i in range(0, 16, 4)], 1
        for i in range(4, 44):
            t = list(w[i - 1])
            if i % 4 == 0:
                t = [self.S[b] for b in t[1:] + t[:1]]
                t[0] ^= r
                r = r << 1 ^ (0x11b if r & 128 else 0)
            w.append([a ^ b for a, b in zip(w[i - 4], t)])
        self.keys = [sum(w[i:i + 4], []) for i in range(0, 44, 4)]

    @staticmethod
    def times(a, b):
        out = 0
        while b:
            out ^= a if b & 1 else 0
            a = a << 1 ^ (0x11b if a & 128 else 0)
            b >>= 1
        return out

    def block(self, b, back):
        mix = (14, 11, 13, 9) if back else (2, 3, 1, 1)
        s = [x ^ k for x, k in zip(b, self.keys[10 if back else 0])]
        for r in range(9, -1, -1) if back else range(1, 11):
            if back:
                s = [self.BACK[s[(i - 4 * (i % 4)) % 16]] ^ self.keys[r][i] for i in range(16)]
            else:
                s = [self.S[s[(i + 4 * (i % 4)) % 16]] for i in range(16)]
            if r != (0 if back else 10):
                s = [self.times(s[4 * c], mix[-i % 4]) ^ self.times(s[4 * c + 1], mix[(1 - i) % 4]) ^ self.times(s[4 * c + 2], mix[(2 - i) % 4]) ^
                     self.times(s[4 * c + 3], mix[(3 - i) % 4]) for c in range(4) for i in range(4)]
            if not back:
                s = [x ^ k for x, k in zip(s, self.keys[r])]
        return bytes(s)

    def ecb(self, data, back=False):
        return b''.join(self.block(data[i:i + 16], back) for i in range(0, len(data), 16))

    def cbc(self, data, iv, back=False):
        out = b''
        for i in range(0, len(data), 16):
            one = data[i:i + 16]
            if back:
                out += bytes(a ^ b for a, b in zip(self.block(one, True), iv))
                iv = one
            else:
                iv = self.block(bytes(a ^ b for a, b in zip(one, iv)), False)
                out += iv
        return out


class Lg(Television):
    """writes: it takes the values of its picture from an app, as before webOS 26; code: that of IP Control, "": it is off"""
    MODES = {'sdr': ['cinema', 'filmMaker', 'expert1', 'expert2', 'normal', 'eco', 'vivid', 'sports', 'game'],
             'hdr': ['hdrCinema', 'hdrFilmMaker', 'hdrCinemaBright', 'hdrStandard', 'hdrVivid', 'hdrGame'],
             'dv': ['dolbyHdrCinema', 'dolbyHdrCinemaBright', 'dolbyHdrStandard', 'dolbyHdrVivid', 'dolbyHdrGame']}

    def __init__(self, address, folder, n=0, writes=False, code='AB12CD34', answers='yes', sound='tv_speaker'):
        super().__init__(address, folder, n)
        self.writes, self.code, self.answers, self.sound = writes, code, answers, sound
        self.keys = set()
        self.deaf = set()   # settings that it says yes to and does not change
        self.given = {}     # what each key was given for
        self.dark = False   # its screen alone
        self.tells = True   # how its power is: an older one does not know that question
        self.mode = {'sdr': 'filmMaker', 'hdr': 'hdrCinema', 'dv': 'dolbyHdrCinema'}
        self.values = {m: {'backlight': 100 if k != 'sdr' else 50, 'contrast': 100 if k != 'sdr' else 85, 'brightness': 50, 'color': 50, 'sharpness': 0,
                           'peakBrightness': 'high', 'hdrDynamicToneMapping': 'on' if k == 'hdr' else 'off'} for k, all in self.MODES.items() for m in all}
        self.listen(3001, self.talk, secured=True)
        if code:
            self.listen(9761, self.talk_code)

    def set(self, name, value, how):
        self.told.append((how, name, value))
        if name in self.deaf:
            return
        if name == 'pictureMode':
            if value in self.MODES[self.kind]:
                self.mode[self.kind] = value
        else:
            self.values[self.mode[self.kind]][name] = value

    # the way of its apps
    def text(self, one, message):
        data = json.dumps(message).encode()
        head = bytes([0x81, len(data)]) if len(data) < 126 else b'\x81\x7e' + struct.pack('>H', len(data)) if len(data) < 65536 else b'\x81\x7f' + struct.pack('>Q', len(data))
        self.send(one, head + data)

    def hear(self, one):
        first, second = exactly(one, 2)
        if not second & 0x80 or first & 0x70:
            raise ValueError('not as a client writes')
        n = second & 127
        n = struct.unpack('>H', exactly(one, 2))[0] if n == 126 else n
        mask, data = exactly(one, 4), exactly(one, n)
        return first & 15, bytes(b ^ mask[i % 4] for i, b in enumerate(data))

    def talk(self, one):
        may = []
        line, fields, _ = head_of(one)
        accept = base64.b64encode(hashlib.sha1((fields['sec-websocket-key'] + '258EAFA5-E914-47DA-95CA-C5AB0DC85B11').encode()).digest()).decode()
        self.send(one, ('HTTP/1.1 101 Switching Protocols\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Accept: %s\r\n\r\n' % accept).encode())
        self.pongs = getattr(self, 'pongs', [])
        known = False
        while True:
            what, data = self.hear(one)
            if what == 10:
                self.pongs.append(data)
                continue
            if what != 1:
                return
            m = json.loads(data)
            self.asked.append(m.get('uri') or m['type'])
            if m['type'] == 'register':
                known = self.register(one, m)
                may = m['payload']['manifest']['permissions']
            elif m['type'] == 'request' and known:
                self.request(one, m, may)
            else:
                self.text(one, {'type': 'error', 'id': m.get('id'), 'error': '401 not registered', 'payload': {}})

    def register(self, one, m):
        p = m['payload']
        if 'signatures' in p.get('manifest', {}) or 'signed' in p.get('manifest', {}):
            self.text(one, {'type': 'error', 'id': m['id'], 'error': '403 Pairing rejected: blacklisted certificate detected', 'payload': {}})
            return False
        # (one that asks for more than its owner said yes to is asked about again)
        asks = set(p['manifest']['permissions'])
        if p.get('client-key') in self.keys and asks <= self.given.get(p['client-key'], asks):
            self.text(one, {'type': 'registered', 'id': m['id'], 'payload': {'client-key': p['client-key']}})
            return True
        self.text(one, {'type': 'response', 'id': m['id'], 'payload': {'pairingType': 'PROMPT', 'returnValue': True}})
        if self.answers == 'never':
            one.recv(1)
            return False
        time.sleep(0.2)
        if self.answers == 'no':
            self.text(one, {'type': 'error', 'id': m['id'], 'error': '403 User rejected pairing request', 'payload': {}})
            return False
        key = '%032x' % (0xabc0 + len(self.keys))
        self.keys.add(key)
        self.given[key] = asks
        self.text(one, {'type': 'registered', 'id': m['id'], 'payload': {'client-key': key}})
        return True

    def request(self, one, m, may):
        uri, p = m['uri'][len('ssap://'):], m.get('payload', {})
        out = {'returnValue': True}
        wrong = None
        if uri == 'com.webos.service.tvpower/power/getPowerState' and self.tells:
            out['state'] = 'Active Standby' if not self.power else 'Screen Off' if self.dark else 'Active'
        elif uri in ('com.webos.service.tvpower/power/turnOffScreen', 'com.webos.service.tvpower/power/turnOnScreen'):
            off = uri.endswith('OffScreen')
            if 'CONTROL_TV_SCREEN' not in may:
                wrong = '401 insufficient permissions'
            else:
                self.told.append(('screen', not off))
                if off and p.get('standbyMode') != 'active':
                    self.power = False
                elif 'screen' not in self.deaf:
                    self.dark = off
        elif uri == 'com.webos.applicationManager/getForegroundAppInfo':
            out['appId'] = 'com.webos.app.hdmi%d' % self.input if self.input else 'netflix'
        elif uri == 'audio/getVolume':
            out['volumeStatus'] = {'volume': self.volume, 'muteStatus': self.mute, 'maxVolume': 100, 'soundOutput': self.sound, 'adjustVolume': True}
        elif uri == 'settings/getSystemSettings':
            now = dict(self.values[self.mode[self.kind]], pictureMode=self.mode[self.kind])
            if set(p['keys']) - set(now):
                wrong = '500 Application error'
            else:
                # (its numbers are texts)
                out.update(category=p['category'], settings={k: str(now[k]) for k in p['keys']})
        elif uri == 'settings/setSystemSettings':
            if not self.writes:
                wrong = '401 insufficient permissions'
            else:
                for k, v in p['settings'].items():
                    self.set(k, v, 'app')
        elif uri == 'audio/setVolume':
            self.volume = p['volume']
            self.told.append(('volume', self.volume))
        elif uri in ('audio/volumeUp', 'audio/volumeDown'):
            self.volume += 1 if uri.endswith('Up') else -1
            self.told.append((uri,))
        elif uri == 'audio/setMute':
            self.mute = p['mute']
            self.told.append(('mute', self.mute))
        elif uri == 'tv/switchInput':
            self.input = int(p['inputId'][-1])
            self.told.append(('input', self.input))
        elif uri == 'system/turnOff':
            self.power = not self.power
            self.told.append(('power', self.power))
        else:
            wrong = '404 no such service or method'
        if wrong:
            self.text(one, {'type': 'error', 'id': m['id'], 'error': wrong, 'payload': {'returnValue': False}})
        else:
            self.text(one, {'type': 'response', 'id': m['id'], 'payload': out})

    # IP Control
    def talk_code(self, one):
        salt = bytes([0x63, 0x61, 0xb8, 0x0e, 0x9b, 0xdc, 0xa6, 0x63, 0x8d, 0x07, 0x20, 0xf2, 0xcc, 0x56, 0x8f, 0xb9])
        key = hashlib.pbkdf2_hmac('sha256', self.code.encode(), salt, 16384, 16)
        while True:
            data = one.recv(4096)
            if not data:
                return
            plain = aes(key, data[16:], 'cbc', aes(key, data[:16], 'ecb', back=True), back=True)
            if b'\r' not in plain:
                return  # (another code: it hangs up)
            line = plain[:plain.index(b'\r')].decode()
            self.asked.append(line)
            name, _, value = line.partition(' ')
            NAMES = {'PICTURE_BACKLIGHT': 'backlight', 'PICTURE_CONTRAST': 'contrast', 'PICTURE_BRIGHTNESS': 'brightness', 'PICTURE_COLOUR': 'color', 'PICTURE_SHARPNESS': 'sharpness'}
            answer = 'OK'
            if line == 'GET_IPCONTROL_STATE':
                answer = 'ON'
            elif name in NAMES:
                self.set(NAMES[name], int(value), 'code')
            elif name == 'PICTURE_MODE':
                # (its word is that of the mode in each kind of signal)
                at = {'vivid': 'Vivid', 'normal': 'Standard', 'cinema': 'Cinema', 'game': 'Game', 'filmMaker': 'FilmMaker'}
                self.set('pictureMode', value if self.kind == 'sdr' else {'hdr': 'hdr', 'dv': 'dolbyHdr'}[self.kind] + at.get(value, value), 'code')
            else:
                answer = 'NG'
            text = (answer + '\n').encode()
            iv = os.urandom(16)
            self.send(one, aes(key, iv, 'ecb') + aes(key, text + bytes(-len(text) % 16), 'cbc', iv))


# ---------------------------------------------------------------------------------------------------------------- Samsung

class Samsung(Television):
    def __init__(self, address, folder, n=0, port=1516, answers='yes', chunked=False):
        super().__init__(address, folder, n)
        self.answers, self.chunked = answers, chunked
        self.keys = set()
        self.lacks = {'peakBrightnessControl'}
        self.mode = {'sdr': 'FilmmakerMode', 'hdr': 'Movie'}
        self.values = {(k, m): {'backlight': 25 if k == 'sdr' else 50, 'contrast': 45, 'brightness': 0, 'color': 25, 'sharpness': 0} for k in self.mode
                       for m in ('Movie', 'FilmmakerMode', 'Standard', 'Natural', 'Eco', 'Dynamic')}
        self.tone = 'Active'
        self.listen(port, self.talk, secured=True)

    def talk(self, one):
        line, fields, body = head_of(one)
        m = json.loads(body)
        p, method = m['params'], m['method']
        self.asked.append(method)

        def answer(result=None, code=0, top=False):
            out = {'jsonrpc': '2.0', 'id': m['id']}
            if code and top:
                out.update(code=code, message='no')
            elif code:
                out['error'] = {'code': code, 'message': 'no'}
            else:
                out['result'] = result
            self.page(one, json.dumps(out), chunked=self.chunked)
        if line != 'POST / HTTP/1.1' or not self.power:
            return
        if method == 'createAccessToken':
            if self.answers == 'never':
                one.recv(1)
                return
            time.sleep(0.2)
            if self.answers == 'no':
                return answer(code=-32010)
            self.keys.add('tok%d_AZ' % len(self.keys))
            return answer({'AccessToken': 'tok%d_AZ' % (len(self.keys) - 1)})
        if p.pop('AccessToken', None) not in self.keys:
            return answer(code=-32010, top=True)
        now = self.values[(self.kind, self.mode[self.kind])]
        with_ = {'backlightControl': 'backlight', 'contrastControl': 'contrast', 'brightnessControl': 'brightness', 'colorControl': 'color', 'sharpnessControl': 'sharpness'}
        if method in self.lacks:
            return answer(code=-32601)
        if method == 'getTVStates':
            return answer({'volume': self.volume, 'mute': 'muteOn' if self.mute else 'muteOff', 'inputSource': 'HDMI%d' % self.input if self.input else 'TV',
                           'pictureMode': self.mode[self.kind] + ('HDR' if self.kind == 'hdr' else ''), 'soundMode': 'Standard'})
        if method == 'getVideoStates':
            return answer({k: now[k] for k in ('contrast', 'brightness', 'color', 'sharpness')})
        if not p:
            if method == 'HDRToneMappingControl':
                return answer({'HDRToneMapping': self.tone})
            return answer({with_[method]: str(now[with_[method]])}) if method in with_ else answer(code=-32601)
        (name, value), = p.items()
        self.told.append((method, value))
        if with_.get(method) == name:
            now[name] = value
        elif method == 'pictureModeControl':
            self.mode[self.kind] = value
        elif method == 'HDRToneMappingControl':
            self.tone = value
        elif method == 'directVolumeControl':
            self.volume = value
        elif method == 'volumeUpDnControl':
            self.volume += 1 if value == 'volumeUp' else -1
        elif method == 'muteControl':
            self.mute = value == 'muteOn'
        elif method == 'inputSourceControl':
            self.input = int(value[-1])
        elif method == 'powerControl':
            self.power = value == 'powerOn'
        answer({name: value})


# ------------------------------------------------------------------------------------------------------------ Sony BRAVIA

class Sony(Television):
    MODES = ['vivid', 'standard', 'cinemaHome', 'cinemaPro', 'custom', 'game']

    def __init__(self, address, folder=None, n=0, key='48213765'):
        super().__init__(address, folder, n)
        self.key = key
        self.mode, self.saving = 'custom', 'low'
        self.values = {m: {'brightness': 30, 'contrast': 90, 'color': 50, 'sharpness': 50, 'xtendedDynamicRange': 'low'} for m in self.MODES}
        self.listen(80, self.talk)

    def talk(self, one):
        line, fields, body = head_of(one)
        service = re.fullmatch(r'POST /sony/(\w+) HTTP/1.1', line).group(1)
        m = json.loads(body)
        method, p = m['method'], (m['params'] or [{}])[0]
        self.asked.append(method)

        def answer(result=None, wrong=None):
            self.page(one, json.dumps({'error': [wrong, 'no'], 'id': m['id']} if wrong else {'result': result, 'id': m['id']}))
        if method not in ('getPowerStatus',) and fields.get('x-auth-psk') != self.key:
            return answer(wrong=403)
        now = self.values[self.mode]
        if (service, method) == ('system', 'getPowerStatus'):
            return answer([{'status': 'active' if self.power else 'standby'}])
        if (service, method) == ('system', 'getSystemInformation'):
            return answer([{'product': 'TV', 'model': 'K-65XR80', 'serial': '1234567'}])
        if (service, method) == ('system', 'getPowerSavingMode'):
            return answer([{'mode': self.saving}] if self.saving else None, None if self.saving else 12)
        if (service, method) == ('avContent', 'getPlayingContentInfo'):
            return answer([{'source': 'extInput:hdmi', 'title': 'HDMI %d' % self.input, 'uri': 'extInput:hdmi?port=%d' % self.input}]) if self.input else answer(wrong=7)
        if (service, method) == ('audio', 'getVolumeInformation'):
            return answer([[{'target': 'headphone', 'volume': 3, 'mute': False, 'maxVolume': 100, 'minVolume': 0},
                            {'target': 'speaker', 'volume': self.volume, 'mute': self.mute, 'maxVolume': 100, 'minVolume': 0}]])
        if (service, method) == ('video', 'getPictureQualitySettings'):
            of = {'brightness': [{'max': 50, 'min': 0, 'step': 1}], 'contrast': [{'max': 100, 'min': 0, 'step': 1}], 'color': [{'max': 100, 'min': 0, 'step': 1}],
                  'sharpness': [{'max': 100, 'min': 0, 'step': 1}], 'xtendedDynamicRange': [{'value': v} for v in ('off', 'low', 'medium', 'high')]}
            return answer([[{'target': 'pictureMode', 'currentValue': self.mode, 'isAvailable': True, 'candidate': [{'value': v} for v in self.MODES]}] +
                           [{'target': k, 'currentValue': str(now[k]), 'isAvailable': True, 'candidate': c} for k, c in of.items()] +
                           [{'target': 'lightSensor', 'currentValue': 'off', 'isAvailable': True, 'candidate': [{'value': 'on'}, {'value': 'off'}]}]])
        self.told.append((method, p))
        if method == 'setPowerStatus':
            self.power = p['status']
        elif method == 'setPowerSavingMode':
            self.saving = p['mode']
        elif method == 'setPlayContent':
            self.input = int(p['uri'][-1])
        elif method == 'setAudioVolume':
            self.volume = self.volume + int(p['volume']) if p['volume'][0] in '+-' else int(p['volume'])
        elif method == 'setAudioMute':
            self.mute = p['status']
        elif method == 'setPictureQualitySettings':
            one_ = p['settings'][0]
            if one_['target'] == 'pictureMode':
                self.mode = one_['value']
            else:
                now[one_['target']] = one_['value']
        else:
            return answer(wrong=12)
        answer([])


# ------------------------------------------------------------------------------------------------------------- Google TV

def varint(n):
    out = b''
    while True:
        out += bytes([n & 127 | (128 if n > 127 else 0)])
        n >>= 7
        if not n:
            return out


def field(number, value):
    return varint(number << 3) + varint(value) if isinstance(value, int) else varint(number << 3 | 2) + varint(len(value)) + value


def fields_of(data):
    out, at = {}, 0

    def number():
        nonlocal at
        value = shift = 0
        while True:
            b = data[at]
            at += 1
            value |= (b & 127) << shift
            shift += 7
            if not b & 128:
                return value
    while at < len(data):
        tag = number()
        if tag & 7 == 0:
            out[tag >> 3] = number()
        else:
            n = number()
            out[tag >> 3] = data[at:at + n]
            at += n
    return out


def rsa_of(der):
    """the two numbers of the key of a certificate: the first BIT STRING of an RSA key in it"""
    at = der.index(bytes.fromhex('06092a864886f70d010101')) + 13  # rsaEncryption, and NULL
    assert der[at] == 3

    def length(at):
        n = der[at]
        return (n, at + 1) if n < 128 else (int.from_bytes(der[at + 1:at + 1 + (n & 127)], 'big'), at + 1 + (n & 127))
    _, at = length(at + 1)
    at += 1  # (no bits left over)
    assert der[at] == 0x30
    _, at = length(at + 1)
    out = []
    for _ in range(2):
        assert der[at] == 2
        n, at = length(at + 1)
        out.append(der[at:at + n].lstrip(b'\0'))
        at += n
    return out


class Google(Television):
    def __init__(self, address, folder, n=0, code='', wrong_answers=0):
        super().__init__(address, folder, n)
        self.code_end = bytes.fromhex(code or 'b2c3')
        self.shown = None
        self.keys = set()
        self.remotes = []
        self.listen(6467, self.talk_pair, secured=True, asks_who=True)
        self.listen(6466, self.talk, secured=True, asks_who=True)

    def say(self, one, data):
        self.send(one, varint(len(data)) + data)

    def hear(self, one):
        n = shift = 0
        while True:
            b = exactly(one, 1)[0]
            n |= (b & 127) << shift
            shift += 7
            if not b & 128:
                break
        return fields_of(exactly(one, n))

    def talk_pair(self, one):
        who = one.getpeercert(binary_form=True)
        with open('%s/%d.crt' % (self.folder, self.n)) as f:
            mine = ssl.PEM_cert_to_DER_cert(f.read())
        ok = field(1, 2) + field(2, 200)
        m = self.hear(one)
        assert m[2] == 200 and fields_of(m[10])[1] == b'atvremote', m
        self.say(one, ok + field(11, field(1, b'television')))
        m = self.hear(one)
        assert fields_of(fields_of(m[20])[1]) == {1: 3, 2: 6}, m
        self.say(one, ok + field(20, field(2, field(1, 3) + field(2, 6)) + field(3, 2)))
        m = self.hear(one)
        assert fields_of(m[30])[2] == 1, m
        want = hashlib.sha256(b''.join(rsa_of(who) + rsa_of(mine)) + self.code_end).digest()
        self.shown = (want[:1] + self.code_end).hex().upper()
        self.say(one, ok + field(31, b''))
        m = self.hear(one)
        if fields_of(m[40])[1] != want:
            self.say(one, field(1, 2) + field(2, 402))
            return
        self.keys.add(who)
        self.say(one, ok + field(41, field(1, want)))

    def status(self, one):
        self.say(one, field(40, field(1, int(self.power))))
        self.say(one, field(50, field(1, 1) + field(6, 100) + field(7, self.volume) + field(8, int(self.mute))))

    def talk(self, one):
        if one.getpeercert(binary_form=True) not in self.keys:
            return
        self.say(one, field(1, field(1, 639) + field(2, field(1, b'65C845') + field(2, b'TCL') + field(3, 1) + field(4, b'14'))))
        m = self.hear(one)
        assert fields_of(m[1])[1] == 1 | 2 | 32 | 64, m
        self.say(one, field(2, b''))
        m = self.hear(one)
        assert 2 in m, m
        self.status(one)
        self.say(one, field(8, field(1, 7)))
        self.remotes.append(one)
        while True:
            m = self.hear(one)
            if 9 in m:
                self.asked.append(('there', fields_of(m[9])[1]))
            if 10 in m:
                key = fields_of(m[10])
                self.told.append((key[1], key[2]))
                if key[1] == 26:
                    self.power = not self.power
                elif key[1] in (24, 25):
                    self.volume += 1 if key[1] == 24 else -1
                elif key[1] == 164:
                    self.mute = not self.mute
                elif 243 <= key[1] <= 246:
                    self.input = key[1] - 242
                self.status(one)


# ------------------------------------------------------------------------------------------------------------------ Roku

class Roku(Television):
    def __init__(self, address, folder=None, n=0, lets=True):
        super().__init__(address, folder, n)
        self.lets = lets
        self.listen(8060, self.talk)

    def talk(self, one):
        line, _, _ = head_of(one)
        self.asked.append(line)
        what = line.split()[1]
        if what == '/query/device-info':
            return self.page(one, '<?xml version="1.0"?><device-info><udn>28001240</udn><is-tv>true</is-tv><power-mode>%s</power-mode><friendly-device-name>'
                             'Kitchen</friendly-device-name></device-info>' % ('PowerOn' if self.power else 'Ready'))
        if what == '/query/active-app':
            return self.page(one, '<active-app><app id="%s" type="tvin" version="1.0.0">Cable</app></active-app>' % ('tvinput.hdmi%d' % self.input if self.input else '12'))
        if not self.lets:
            return self.page(one, '', '403 Forbidden')
        key = what.split('/')[-1]
        self.told.append((line.split()[0], key))
        if key.startswith('Power'):
            self.power = key == 'PowerOn'
        elif key.startswith('InputHDMI'):
            self.input = int(key[-1])
        elif key.startswith('Volume'):
            self.volume += {'VolumeUp': 1, 'VolumeDown': -1}.get(key, 0)
        self.page(one, '')


ALL = {'lg': Lg, 'samsung': Samsung, 'sony': Sony, 'google': Google, 'roku': Roku}


# ------------------------------------------------------------------------------------------------------- who there is

def description(maker, name, model, uuid, more=''):
    return ('<?xml version="1.0"?><root xmlns="urn:schemas-upnp-org:device-1-0"><device><friendlyName>%s</friendlyName><manufacturer>%s</manufacturer>'
            '<modelName>%s</modelName><UDN>uuid:%s</UDN>%s</device></root>' % (name, maker, model, uuid, more))


DESCRIBED = {
    'lg': ('urn:lge-com:service:webos-second-screen:1', 1184, description('LG Electronics', '[LG] webOS TV OLED65C5ELB', 'LG Smart TV', 'aaaa-1')),
    'samsung': ('urn:schemas-upnp-org:device:MediaRenderer:1', 9197, description('Samsung Electronics', '[TV] Living &amp; dining', 'QE65S95D', 'bbbb-2')),
    'sony': ('urn:schemas-sony-com:service:ScalarWebAPI:1', 52323, description('Sony Corporation', 'BRAVIA XR', 'K-65XR80', 'cccc-3', '<av:X_ScalarWebAPI_DeviceInfo/>')),
    'roku': ('roku:ecp', 8061, description('Roku', 'Kitchen', 'TCL Roku TV', 'dddd-4')),
}


class Announces:
    """answers a question to all of SSDP for a kind of device, and has the page that it says"""

    def __init__(self, address, kind, port, page, group='239.255.255.250', at=1900, location=None):
        self.address, self.kind, self.asked = address, kind, 0
        self.location = location or 'http://%s:%d/description.xml' % (address, port)
        self.server = Server(address, port, lambda one: (head_of(one), one.sendall(('HTTP/1.1 200 OK\r\nContent-Length: %d\r\n\r\n%s' % (len(page.encode()), page)).encode()))) if port else None
        self.socket = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.socket.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        self.socket.bind((group, at))
        self.socket.setsockopt(socket.IPPROTO_IP, socket.IP_ADD_MEMBERSHIP, socket.inet_aton(group) + socket.inet_aton(address))
        self.out = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.out.bind((address, 0))
        # (and what is asked of it alone)
        self.own = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        self.own.bind((address, at))
        for one in (self.socket, self.own):
            threading.Thread(target=self.run, args=(one,), daemon=True).start()

    def run(self, one):
        while True:
            try:
                data, who = one.recvfrom(2048)
                answer = self.answer(data)
                if answer:
                    self.asked += 1
                    self.out.sendto(answer, who)
            except OSError:
                return

    def answer(self, data):
        if b'ST: ' + self.kind.encode() + b'\r\n' not in data:
            return None
        return ('HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=1800\r\nLOCATION: %s\r\nST: %s\r\n\r\n' % (self.location, self.kind)).encode()

    def close(self):
        self.socket.close()
        self.own.close()
        self.out.close()
        if self.server:
            self.server.close()


def labels(*names):
    return b''.join(bytes([len(n)]) + n.encode() for n in names) + b'\0'


class AnnouncesGoogle(Announces):
    """mDNS, with the names of its answer pointing to that of the question, as they are written"""

    def __init__(self, address, name, id='AA:BB:CC:DD:EE:FF'):
        self.name, self.id = name, id
        super().__init__(address, '', 0, '', '224.0.0.251', 5353)

    def answer(self, data):
        service = labels('_androidtvremote2', '_tcp', 'local')
        if data[12:12 + len(service)] != service:
            return None
        own = bytes([len(self.name.encode())]) + self.name.encode() + b'\xc0\x0c'
        text = b'bt=' + self.id.encode()
        body = service + b'\0\x0c\0\x01' + b'\xc0\x0c\0\x0c\0\x01\0\0\0\x0a' + struct.pack('>H', len(own)) + own
        at = 0xc000 | 12 + len(body) - len(own)
        body += struct.pack('>HHHIH', at, 16, 1, 10, len(text) + 1) + bytes([len(text)]) + text
        return data[:2] + b'\x84\0' + struct.pack('>HHHH', 1, 1, 0, 1) + body
