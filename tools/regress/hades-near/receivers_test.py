# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-near and receivers that are not there (receivers.py), all in a network that only this test is in: a namespace of
# its own, with the addresses of a home and the real ports.
#   receivers_test.py <hades-near> answers | faults [<rounds>] | seek | player <player_test>
import collections
import os
import random
import re
import shutil
import socket
import subprocess
import sys
import tempfile
import threading
import time

import receivers as R

PC, WIDE = '192.168.77.1', '192.168.77.255'
if os.environ.get('HADES_NEAR_TEST_INSIDE') != 'yes':
    net = 'set -e; ip link set lo up; ip link add home type dummy; ip link set home up multicast on; ip link add away type dummy; ip link set away up;' \
          'ip addr add %s/24 brd + dev home;' % PC + ''.join('ip addr add 192.168.77.%d/24 dev home;' % n for n in range(10, 20)) + \
          'ip addr add 203.0.113.5/24 dev away; exec "$@"'
    os.environ['HADES_NEAR_TEST_INSIDE'] = 'yes'
    os.execvp('unshare', ['unshare', '-rn', 'sh', '-c', net, 'sh', sys.executable] + sys.argv)

NEAR, WHAT = sys.argv[1], sys.argv[2]
bad = checks = 0


def check(good, what, got=''):
    global bad, checks
    checks += 1
    if not good:
        bad += 1
        print('FAIL: %s: %s' % (what, got), flush=True)


class Program:
    """hades-near, with this test in the place of the player"""

    def __init__(self, line=None):
        mine, its = socket.socketpair()
        self.process = subprocess.Popen([NEAR], stdin=its, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, close_fds=True)
        its.close()
        self.socket = mine
        self.start = time.monotonic()
        if line is not None:
            self.socket.sendall(line)

    def all(self, seconds=12):
        """the lines that it says until it ends, and how it ends"""
        have = b''
        self.socket.settimeout(seconds)
        try:
            while True:
                more = self.socket.recv(65536)
                if not more:
                    break
                have += more
        except (socket.timeout, ConnectionResetError):
            pass
        self.took = time.monotonic() - self.start
        self.socket.close()
        try:
            self.ends = self.process.wait(3)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.ends = 'never'
        self.told = self.process.stdout.read().decode(errors='replace')
        return have.decode('utf-8', errors='strict').split('\n')


def ask(brand, address, end='\n'):
    p = Program(('ask %s %s%s' % (brand, address, end)).encode())
    return p, p.all()


def well(p, what):
    """it ended by itself, and no sanitizer had anything to say"""
    check(p.ends == 0 and not p.told, what + ', and it ends well', '%s %s' % (p.ends, p.told[:400]))


SAYS = {
    'denon': ['said Atmos/TrueHD', 'mode Dolby Atmos', 'heard on truehd-atmos 48000 7.1.0 0.0.0 FL,FR,FC,LFE,SL,SR,BL,BR 2'],
    'onkyo': ['said Dolby Atmos/Dolby TrueHD', 'mode Dolby Atmos', 'heard on truehd-atmos 48000 7.1.0 5.1.4 - 0'],
    'yamaha': ['said Dolby Atmos/TrueHD', 'heard on truehd-atmos 48000 0.0.0 0.0.0 - 0'],
    'sonos': ['heard on truehd-atmos 0 7.1.4 0.0.0 - 0'],
    'anthem': ['said Atmos', 'mode Dolby Surround', 'heard on atmos 48000 7.1.0 0.0.0 - 0'],
    'arcam': ['said Dolby Atmos', 'mode Dolby Surround', 'heard on atmos 48000 7.1.0 0.0.0 - 0'],
}
ASKED = {
    'denon': [b'PW?', b'MS?', b'SYSDA ?', b'SYSMI ?', b'SSINFAISFSV ?', b'OPINFINS ?', b'OPINFASP ?'],
    'onkyo': [b'!1PWRQSTN', b'!1IFAQSTN'],
    'anthem': [b'Z1POW?', b'Z1AIF?', b'Z1AIC?', b'Z1SRT?', b'Z1ALM?'],
    'arcam': [bytes([0x21, 1, c, 1, 0xf0, 0x0d]) for c in (0, 0x43, 0x44, 0x10, 0x11)],
}


def answers():
    for brand, (port, talk) in R.BRANDS.items():
        r = R.Receiver('192.168.77.10', port, talk())
        p, said = ask(brand, '192.168.77.10')
        check(said == ['hades-near 1'] + SAYS[brand] + [''], brand, said)
        check(p.took < 1.5, brand + ' in little time', '%.2f s' % p.took)
        well(p, brand)
        time.sleep(0.05)
        check(len(r.ended) == 1, brand + ': it hangs up', r.ended)
        if brand in ASKED:
            check(r.asked == ASKED[brand], brand + ': what it is asked', r.asked)
        else:
            check(len(r.asked) == 1 and (b'getSignalInfo' if brand == 'yamaha' else b'GetZoneInfo') in r.asked[0], brand + ': what it is asked', r.asked)
        r.close()
    # off, and an older one, that does not answer everything
    r = R.Receiver('192.168.77.10', 23, R.lines({b'PW?': b'PWSTANDBY\r'}, b'\r'))
    p, said = ask('denon', '192.168.77.10')
    check(said[1:] == ['heard standby unknown 0 0.0.0 0.0.0 - 0', ''] and p.took < 0.5, 'one that is off', (said, p.took))
    r.close()
    r = R.Receiver('192.168.77.10', 23, R.lines({b'PW?': b'PWON\r', b'MS?': b'MSDTS SURROUND\r'}, b'\r'))
    p, said = ask('denon', '192.168.77.10')
    check(said[1:] == ['mode DTS SURROUND', 'heard on unknown 0 0.0.0 0.0.0 - 0', ''] and p.took < 2.5, 'an older one', (said, p.took))
    r.close()
    # two at once, each with its own
    a, b = R.Receiver('192.168.77.10', 23, R.BRANDS['denon'][1]()), R.Receiver('192.168.77.11', 14999, R.BRANDS['anthem'][1]())
    one, two = Program(b'ask denon 192.168.77.10\n'), Program(b'ask anthem 192.168.77.11\n')
    check(two.all()[1:-1] == SAYS['anthem'] and one.all()[1:-1] == SAYS['denon'], 'two at once')
    a.close()
    b.close()


def faults(rounds):
    # what is no question of the player's
    for line in (b'', b'\n', b'ask\n', b'ask denon\n', b'ask denon 192.168.77.10 \n', b'quit\n', b'ask \xff 192.168.77.10\n', b'seek\n', b'seek x\n', b'seek 0\n', b'seek 99999999999999999999\n',
                 b'seek 5 5\n', b'a' * 5000, b'ask denon\x00192.168.77.10\n'):
        p = Program(line)
        if not line:
            p.socket.shutdown(socket.SHUT_WR)
        said = p.all()
        check(said[0] == 'hades-near 1' and all(x == '' or x == 'error address' for x in said[1:]) and p.ends in (0, 1) and not p.told, 'a line that is none: %r' % line[:30], (said, p.ends, p.told[:300]))
    for brand, address, word in (('sony', '192.168.77.10', 'brand'), ('denon', '203.0.113.5', 'address'), ('denon', '127.0.0.1', 'address'), ('denon', 'receiver', 'address'),
                                 ('denon', '192.168.77.10', 'unreachable'), ('denon', '192.168.77.0x10', 'address'), ('denon', '192.168.77', 'address')):
        p, said = ask(brand, address)
        check(said == ['hades-near 1', 'error ' + word, ''], '%s %s' % (brand, address), said)
        well(p, '%s %s' % (brand, address))
    # one that is not in the network
    p, said = ask('denon', '192.168.77.99')
    check(said[1] == 'error unreachable' and p.took < 4, 'nobody at that address', (said, p.took))

    def alone(brand, talk, what, want, seconds):
        r = R.Receiver('192.168.77.10', R.BRANDS[brand][0], talk)
        p, said = ask(brand, '192.168.77.10')
        check(said[1:-1] == want, what, said)
        check(p.took < seconds, what + ', in its time', '%.2f s' % p.took)
        well(p, what)
        r.close()

    def quiet(one, me):
        R.until_gone(one)

    def hangs_up(one, me):
        one.recv(4096)

    def drips(data, wait):
        def talk(one, me):
            for i in range(len(data)):
                one.sendall(data[i:i + 1])
                time.sleep(wait)
            R.until_gone(one)
        return talk

    def pours(piece, times):
        def talk(one, me):
            for _ in range(times):
                one.sendall(piece)
            R.until_gone(one)
        return talk

    alone('denon', quiet, 'one that says nothing', ['error silent'], 2.5)
    alone('yamaha', quiet, 'a page that never comes', ['error silent'], 2.5)
    alone('denon', hangs_up, 'one that hangs up', ['error silent'], 1.5)
    alone('onkyo', pours(b'SSH-2.0-OpenSSH\r\n', 1), 'something that is none', ['error other'], 1)
    alone('denon', pours(b'login: \r', 100), 'something that talks in lines', ['error other'], 2)
    alone('anthem', pours(b'\xff' * 65536, 4), 'one that never stops', ['error other'], 2)
    alone('denon', drips(b'PWON\r' * 400, 0.02), 'one that never ends', ['error silent'], 5)
    alone('denon', drips(b''.join(R.DENON.values()), 0.005), 'one that is slow', SAYS['denon'], 3)
    alone('yamaha', drips(R.YAMAHA, 0.003), 'a page that is slow', SAYS['yamaha'], 3)
    alone('sonos', R.http(R.SONOS, stays=True), 'a page that does not hang up', SAYS['sonos'], 0.8)
    alone('yamaha', R.http(R.page('{"response_code":0,"audio":{"format":"' + 'A' * 40000 + '"}}')), 'a page that does not fit', ['error silent'], 2)
    said = b'SYSDA \x1b[2J\x00\x07PCM\xe2\x80\xae' + b'z' * 200 + b'\r'
    alone('denon', R.lines({**R.DENON, b'SYSDA ?': said}, b'\r'), 'words that no screen may have', ['said (2J PCM ' + 'z' * 39, SAYS['denon'][1], SAYS['denon'][2].replace('truehd-atmos', 'pcm')], 1.5)

    # the player goes away in the middle: nothing is left
    r = R.Receiver('192.168.77.10', 23, drips(b'PWON\r' * 400, 0.02))
    p = Program(b'ask denon 192.168.77.10\n')
    time.sleep(0.3)
    p.socket.close()
    try:
        check(p.process.wait(1) in (0, 1), 'it ends with the player', p.process.returncode)
    except subprocess.TimeoutExpired:
        p.process.kill()
        check(False, 'it ends with the player', 'it goes on')
    r.close()

    # answers of any brand, broken
    rnd = random.Random(31)
    kept = 0
    for i in range(rounds):
        brand = rnd.choice(list(R.BRANDS))
        whole = {'denon': b''.join(R.DENON.values()), 'onkyo': b''.join(R.ONKYO.values()), 'yamaha': R.YAMAHA, 'sonos': R.SONOS, 'anthem': b''.join(R.ANTHEM.values()),
                 'arcam': b''.join(b'\x21\x01' + bytes([c, 0, len(v)]) + v + b'\r' for c, v in R.ARCAM.items())}[brand]
        data = bytearray(whole)
        for _ in range(rnd.randint(1, 4)):
            at = rnd.randrange(len(data))
            how = rnd.randrange(3)
            if how == 0:
                data[at] = rnd.randrange(256)
            elif how == 1:
                del data[at:at + rnd.randint(1, 20)]
            else:
                data[at:at] = data[:rnd.randint(1, 60)]
            data = data or bytearray(b'x')

        def talk(one, me, data=bytes(data)):
            one.sendall(data)
            one.shutdown(socket.SHUT_WR)
            R.until_gone(one)
        r = R.Receiver('192.168.77.10', R.BRANDS[brand][0], talk)
        p, said = ask(brand, '192.168.77.10')
        form = r'(said [^\x00-\x1f\x7f]{1,47}\n)?(mode [^\x00-\x1f\x7f]{1,47}\n)?heard (on|standby) [a-z-]+[0-9]{0,2} [0-9]{1,6} \d+\.\d+\.\d+ \d+\.\d+\.\d+ (-|[A-Z0-9,]+) \d+\n'
        good = re.fullmatch('hades-near 1\n(' + form + '|error (silent|other)\n)', '\n'.join(said))
        kept += said[-2].startswith('heard')
        check(good and p.ends == 0 and not p.told, 'broken, number %d (%s, %r)' % (i, brand, bytes(data[:60])), (said, p.ends, p.told[:300]))
        r.close()
    check(rounds < 50 or kept > rounds // 10, 'some of the broken ones still say something', kept)


DESCRIPTION = '<?xml version="1.0"?><root xmlns="urn:schemas-upnp-org:device-1-0"><device><friendlyName>%s</friendlyName><manufacturer>%s</manufacturer><modelName>%s</modelName>%s</device></root>'


def at(address, port, path):
    return lambda data: None if b'MediaRenderer' not in data else ('HTTP/1.1 200 OK\r\nCACHE-CONTROL: max-age=180\r\nLOCATION: http://%s:%d%s\r\nST: urn:schemas-upnp-org:device:MediaRenderer:1\r\n\r\n' %
                                                                 (address, port, path)).encode()


def seek():
    away = []
    here = [
        # a Denon, that says so twice as they all do; a bar of Sonos, for its own kind of device; an Onkyo and a Pioneer
        R.Ssdp('192.168.77.10', at('192.168.77.10', 60006, '/desc.xml')), R.Receiver('192.168.77.10', 60006, R.http(R.page(DESCRIPTION % ('Living room', 'Denon', 'AVR-X3800H', '')))),
        R.Ssdp('192.168.77.11', lambda data: at('192.168.77.11', 1400, '/xml/device_description.xml')(b'MediaRenderer') if b'ZonePlayer' in data else None),
        R.Receiver('192.168.77.11', 1400, R.http(R.page(DESCRIPTION % ('192.168.77.11', 'Sonos, Inc.', 'Sonos Arc', '<roomName>Sal\u00f3n</roomName>')))),
        R.Broadcast('192.168.77.12', WIDE, 'TX-NR696'), R.Broadcast('192.168.77.13', WIDE, 'VSX-LX505', b'!pECNQSTN'),
        # a TV, one with no HDMI, one whose page never comes, one that never ends it, one that is of no use
        R.Ssdp('192.168.77.14', at('192.168.77.14', 8080, '/tv.xml')), R.Receiver('192.168.77.14', 8080, R.http(R.page(DESCRIPTION % ('TV', 'LG Electronics', 'LG TV', '')))),
        R.Ssdp('192.168.77.15', at('192.168.77.15', 8080, '/one.xml')), R.Receiver('192.168.77.15', 8080, R.http(R.page(DESCRIPTION % ('Kitchen', 'Sonos, Inc.', 'Sonos One', '')))),
        R.Ssdp('192.168.77.16', at('192.168.77.16', 8080, '/quiet.xml')), R.Receiver('192.168.77.16', 8080, lambda one, me: R.until_gone(one)),
        R.Ssdp('192.168.77.17', at('192.168.77.17', 8080, '/long.xml')), R.Receiver('192.168.77.17', 8080, lambda one, me: [one.sendall(b'<a>' * 20000) for _ in range(100)]),
        # one that sends it somewhere else: to another device, and out of the home
        R.Ssdp('192.168.77.18', at('192.168.77.19', 9999, '/set?volume=100')), R.Ssdp('192.168.77.18', at('203.0.113.5', 9999, '/hello')),
    ]
    for address in ('192.168.77.19', '203.0.113.5'):
        away.append(R.Receiver(address, 9999, R.http(R.page('x'))))
    out = R.Ssdp('203.0.113.5', lambda data: None)
    time.sleep(0.1)
    p = Program(b'seek 4000\n')
    said = p.all()
    check(said[0] == 'hades-near 1' and said[-2:] == ['ok', ''], 'looking for them', said)
    check(sorted(said[1:-2]) == ['found denon 192.168.77.10 Living room (AVR-X3800H)', 'found onkyo 192.168.77.12 TX-NR696', 'found onkyo 192.168.77.13 VSX-LX505', 'found sonos 192.168.77.11 Sal\u00f3n (Sonos Arc)'],
          'who there is, each one once', said)
    check(3.8 < p.took < 4.8, 'for as long as it is told', '%.2f s' % p.took)
    well(p, 'looking for them')
    check(not any(r.asked for r in away), 'nobody sends it to another', [r.asked for r in away])
    check(len(here[1].asked) == 1, 'each page is read once', len(here[1].asked))
    asked = collections.Counter(data for data, who in here[0].asked)
    check(len(asked) == 2 and all(d.startswith(b'M-SEARCH * HTTP/1.1\r\n') and n == 3 for d, n in asked.items()), 'what it asks all, more than once', here[0].asked)
    check({who[0] for data, who in here[0].asked} == {PC}, 'once in each network', here[0].asked)
    check(not out.asked, 'and nobody out of the home', out.asked)
    for x in here + away + [out]:
        x.close()
    # nobody
    p = Program(b'seek 500\n')
    said = p.all()
    check(said == ['hades-near 1', 'ok', ''], 'nobody', said)
    # and thirty and more that answer: it takes the first ones, and it ends
    lots = [R.Broadcast('192.168.77.%d' % n, WIDE, 'N%d' % n) for n in range(10, 20)]
    time.sleep(0.05)
    p = Program(b'seek 1000\n')
    said = p.all()
    check(len(said) == 13 and said[-2] == 'ok', 'ten at once', said)
    for x in lots:
        x.close()


def player(program):
    """the player's own side (Kodi: xbmc/network/ReceiverLink.cpp) with this program, each connection with one, as systemd does it"""
    folder = tempfile.mkdtemp(prefix='hades-near.')
    path = folder + '/near.sock'
    listens = socket.socket(socket.AF_UNIX)
    listens.bind(path)
    listens.listen(4)

    def serve():
        while True:
            one = listens.accept()[0]
            subprocess.Popen([NEAR], stdin=one, stdout=subprocess.DEVNULL, close_fds=True)
            one.close()
    threading.Thread(target=serve, daemon=True).start()

    def says(*what):
        start = time.monotonic()
        said = subprocess.run([program, what[0], path] + list(what[1:]), capture_output=True, text=True, timeout=30)
        check(not said.stderr and said.returncode == 0, 'the player ends well', said.stderr[:400])
        return said.stdout.strip(), time.monotonic() - start

    want = {
        'denon': 'on truehd-atmos 48000 7.1.0 0.0.0 FL,FR,FC,LFE,SL,SR,BL,BR 2 said=Atmos/TrueHD mode=Dolby Atmos',
        'onkyo': 'on truehd-atmos 48000 7.1.0 5.1.4 - 0 said=Dolby Atmos/Dolby TrueHD mode=Dolby Atmos',
        'yamaha': 'on truehd-atmos 48000 0.0.0 0.0.0 - 0 said=Dolby Atmos/TrueHD mode=',
        'sonos': 'on truehd-atmos 0 7.1.4 0.0.0 - 0 said= mode=',
        'anthem': 'on atmos 48000 7.1.0 0.0.0 - 0 said=Atmos mode=Dolby Surround',
        'arcam': 'on atmos 48000 7.1.0 0.0.0 - 0 said=Dolby Atmos mode=Dolby Surround',
    }
    for brand, (port, talk) in R.BRANDS.items():
        r = R.Receiver('192.168.77.10', port, talk())
        said, took = says('ask', brand, '192.168.77.10')
        check(said == want[brand] and took < 1.5, 'the player hears a ' + brand, (said, took))
        r.close()
    check(says('ask', 'denon', '192.168.77.10')[0] == 'unreachable', 'nobody there')
    check(says('ask', 'denon', '203.0.113.5')[0] == 'address', 'an address that is not of a home')
    r = R.Receiver('192.168.77.10', 23, lambda one, me: R.until_gone(one))
    check(says('ask', 'denon', '192.168.77.10')[0] == 'silent', 'one that says nothing')
    r.close()
    here = [R.Broadcast('192.168.77.12', WIDE, 'TX-NR696'), R.Broadcast('192.168.77.13', WIDE, 'VSX-LX505', b'!pECNQSTN')]
    time.sleep(0.05)
    said, took = says('seek', '1500')
    check(sorted(said.split('\n')) == ['ok', 'onkyo 192.168.77.12 TX-NR696', 'onkyo 192.168.77.13 VSX-LX505'] and took < 3, 'who there is, to the player', (said, took))
    for x in here:
        x.close()
    listens.close()
    shutil.rmtree(folder)


if WHAT == 'player':
    player(sys.argv[3])
elif WHAT == 'faults':
    faults(int(sys.argv[3]) if len(sys.argv) > 3 else 100)
else:
    {'answers': answers, 'seek': seek}[WHAT]()
print('%s: %d failed of %d checks' % ('FAILED' if bad else 'PASSED', bad, checks), flush=True)
os._exit(1 if bad else 0)
