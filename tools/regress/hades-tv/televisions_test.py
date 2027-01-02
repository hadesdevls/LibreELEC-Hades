# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-tv and televisions that are not there (televisions.py), all in a network that only this test is in: a namespace of
# its own, with the addresses of a home and the real ports.
#   televisions_test.py <hades-tv> brands | faults [<rounds>] | seek | player <player_test>
import json
import os
import random
import re
import shutil
import signal
import socket
import subprocess
import sys
import tempfile
import threading
import time

import televisions as T

PC, TV = '192.168.77.1', '192.168.77.10'
if os.environ.get('HADES_TV_TEST_INSIDE') != 'yes':
    net = 'set -e; ip link set lo up; ip link add home type dummy; ip link set home up multicast on; ip link add away type dummy; ip link set away up;' \
          'ip addr add %s/24 brd + dev home; ip route add 224.0.0.0/4 dev home;' % PC + ''.join('ip addr add 192.168.77.%d/24 dev home;' % n for n in range(10, 20)) + \
          'ip addr add 203.0.113.5/24 dev away; exec "$@"'
    os.environ['HADES_TV_TEST_INSIDE'] = 'yes'
    os.execvp('unshare', ['unshare', '-rn', 'sh', '-c', net, 'sh', sys.executable] + sys.argv)

PROGRAM, WHAT = sys.argv[1], sys.argv[2]
FOLDER = tempfile.mkdtemp(prefix='hades-tv-')
bad = checks = 0


def check(good, what, got=''):
    global bad, checks
    checks += 1
    if not good:
        bad += 1
        print('FAIL: %s: %s' % (what, str(got)[:600]), flush=True)


class Program:
    """hades-tv, with this test in the place of the player"""

    def __init__(self, line=None):
        mine, its = socket.socketpair()
        self.process = subprocess.Popen([PROGRAM], stdin=its, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, close_fds=True)
        its.close()
        self.socket = mine
        self.socket.settimeout(80)
        self.have = b''
        self.greeting = self.line()
        if line is not None:
            self.say(line)

    def say(self, line):
        self.socket.sendall(line.encode() + b'\n')

    def line(self):
        while b'\n' not in self.have:
            try:
                more = self.socket.recv(65536)
            except (socket.timeout, ConnectionResetError):
                return None
            if not more:
                return None
            self.have += more
        line, _, self.have = self.have.partition(b'\n')
        return line.decode()

    def all(self):
        """what it says up to its ok, or its error"""
        out = []
        start = time.monotonic()
        while True:
            line = self.line()
            if line is None:
                out.append('(gone)')
            else:
                out.append(line)
            if line is None or line == 'ok' or line.startswith('error '):
                self.took = time.monotonic() - start
                return out

    def ask(self, line):
        self.say(line)
        return State(self.all())

    def ends(self, what):
        """it ends with the player, and no sanitizer had anything to say"""
        self.socket.close()
        try:
            how = self.process.wait(4)
        except subprocess.TimeoutExpired:
            self.process.kill()
            how = 'never'
        said = self.process.stdout.read().decode(errors='replace')
        check(how == 0 and not said, what + ', and it ends well', '%s %s' % (how, said[:500]))


class Said(dict):
    def __missing__(self, name):
        return (None,) * 4


class State:
    def __init__(self, lines):
        self.lines, self.how = lines, lines[-1]
        self.numbers, self.words, self.modes, self.rest = Said(), Said(), Said(), Said()
        for line in lines[:-1]:
            w = line.split(' ')
            if w[0] == 'number':
                self.numbers[w[1]] = (int(w[2]), int(w[3]), int(w[4]), w[5])
            elif w[0] == 'word':
                self.words[w[1]] = (w[2], w[3], w[4])
            elif w[0] == 'modes':
                self.modes[w[1]] = w[2].split(',')
            else:
                self.rest[w[0]] = ' '.join(w[1:])

    def __repr__(self):
        return ' | '.join(self.lines)


def pair(brand, address=TV, key='-', code=None):
    p = Program('pair %s %s %s' % (brand, address, key))
    asks = []
    while True:
        said = p.line()
        if said is None or not said.startswith('ask '):
            break
        asks.append(said)
        if said in ('ask code', 'ask again'):
            p.say('code ' + code(len(asks)))
    p.have = (said or '').encode() + b'\n' + p.have
    out = p.all()
    p.ends('pairing with ' + brand)
    return asks, out, (out[0].split(' ')[1:] if out[0].startswith('paired ') else [None, None]), p


def opened(brand, pin, key, code='-', address=TV):
    p = Program('open %s %s %s %s %s' % (brand, address, pin, key, code))
    return p, State(p.all())


# --------------------------------------------------------------------------------------------------------------- each brand

def lg():
    pin = T.pin_of(FOLDER, 0)
    # ---- webOS 26: the picture only with the code of IP Control
    tv = T.Lg(TV, FOLDER)
    asks, out, (its, key), p = pair('lg')
    check(asks == ['ask press'] and its == pin and key[:2] == 's:' and key[2:] in tv.keys and out[-1] == 'ok', 'lg asks its owner once', (asks, out))
    p, s = opened('lg', pin, key)
    check(s.how == 'ok' and s.rest == {'power': 'on', 'input': '2', 'kind': 'sdr', 'way': 'wanted', 'can': 'off,input,louder,quieter'}, 'lg says how it is', s)
    check(s.numbers['volume'] == (12, 0, 100, 'may') and s.numbers['backlight'] == (50, 0, 100, 'says') and s.numbers['sharpness'] == (0, 0, 50, 'says') and
          s.words['mode'] == ('filmMaker', '-', 'says') and s.modes == {} and s.words['mute'] == ('off', 'on,off', 'may'), 'and what it does not take without a code', s)
    check(tv.told == [], 'nothing has changed in it', tv.told)
    check(p.ask('set backlight 60').how == 'error cannot' and tv.told == [], 'and it is not tried', tv.told)
    s = p.ask('set volume 20')
    check(s.numbers['volume'][0] == 20, 'its volume', s)
    s = p.ask('do louder')
    check(s.numbers['volume'][0] == 21, 'louder', s)
    check(p.ask('do quieter').numbers['volume'][0] == 20, 'quieter')
    check(p.ask('set mute on').words['mute'][0] == 'on', 'mute')
    s = p.ask('set input 3')
    check(s.rest['input'] == '3' and tv.input == 3, 'another input', s)
    tv.input = 0
    check(p.ask('read').rest['input'] == '9', 'an app of its own')
    tv.input = 2
    # ---- its screen alone, with the rest of it awake
    tv.told = []
    s = p.ask('set panel off')
    check(s.words['panel'] == ('off', 'on,off', 'may') and s.rest['power'] == 'on' and s.numbers['volume'][0] == 20 and tv.power and tv.told == [('screen', False)], 'its screen is off, and its sound on', (s, tv.told))
    check(p.ask('read').words['panel'][0] == 'off', 'and it says so')
    check(p.ask('give panel on off -').lines == ['ok'] and not tv.dark and p.ask('give panel on off -').how == 'ok' and len(tv.told) == 2, 'and it is lit again, once', tv.told)
    tv.power, tv.dark = True, False
    tv.deaf.add('screen')
    check(p.ask('set panel off').how == 'error ignored' and p.took < 4, 'a screen that says yes and stays on', p.took)
    tv.deaf.clear()
    tv.power = True
    p.ends('lg')
    # (a key of before, for which its owner said yes to less: it opens, and nobody is asked again)
    tv.keys.add('old')
    tv.given['old'] = tv.given[key[2:]] - {'CONTROL_TV_SCREEN'}
    p, s = opened('lg', pin, 'old')
    check(s.how == 'ok' and s.words['panel'] == ('on', 'on,off', 'may'), 'a key of before opens it', s)
    check(p.ask('set panel off').how == 'error cannot' and not tv.dark and p.ask('read').words['panel'][2] == 'says', 'and it is known that its screen stays on')
    p.ends('lg')
    for wrong, way in (('WRONG123', 'wrong'), ('AB12CD34', 'good')):
        p, s = opened('lg', pin, key, wrong)
        check(s.how == 'ok' and s.rest['way'] == way and s.numbers['backlight'][3] == ('may' if way == 'good' else 'says'), 'a code that is ' + way, s)
        if way == 'good':
            check(s.modes == {'sdr': ['cinema', 'filmMaker', 'normal', 'eco', 'vivid', 'sports', 'game'],
                              'hdr': ['hdrCinema', 'hdrFilmMaker', 'hdrStandard', 'hdrVivid', 'hdrGame'],
                              'dv': ['dolbyHdrCinema', 'dolbyHdrStandard', 'dolbyHdrVivid', 'dolbyHdrGame']}, 'only the modes that IP Control has a word for', s.modes)
            tv.told = []
            s = p.ask('set backlight 61')
            check(s.how == 'ok' and s.numbers['backlight'][0] == 61 and tv.told == [('code', 'backlight', 61)], 'brightness, by IP Control', (s, tv.told))
            check(p.ask('set mode cinema').words['mode'][0] == 'cinema', 'its mode')
            check(p.ask('set black 48').numbers['black'][0] == 48 and p.ask('set colour 55').numbers['colour'][0] == 55, 'black level and colour')
            check(p.ask('set mode expert1').how == 'error cannot', 'a mode that it has no word for')
            for value in ('101', '-1', '5x'):
                check(p.ask('set backlight ' + value).how == 'error cannot', 'backlight ' + value)
            tv.kind = 'dv'
            s = p.ask('read')
            check(s.rest['kind'] == 'dv' and s.words['mode'][0] == 'dolbyHdrCinema' and s.numbers['backlight'][0] == 100, 'it shows Dolby Vision', s)
            check(p.ask('set mode dolbyHdrStandard').words['mode'][0] == 'dolbyHdrStandard' and tv.mode == {'sdr': 'cinema', 'hdr': 'hdrCinema', 'dv': 'dolbyHdrStandard'}, 'its mode of Dolby Vision', tv.mode)
            # ---- to give it back: only what the player put
            p.ask('set backlight 70')
            check(p.ask('give backlight 100 71 -').how == 'error touched' and p.ask('give backlight 100 70 dolbyHdrCinema').how == 'error elsewhere' and
                  tv.values['dolbyHdrStandard']['backlight'] == 70, 'what somebody else changed is left alone')
            s = p.ask('give backlight 100 70 dolbyHdrStandard')
            check(s.lines == ['ok'] and tv.values['dolbyHdrStandard']['backlight'] == 100 and p.took < 0.5, 'and its own is given back, in little time', (s, p.took))
            told = len(tv.told)
            check(p.ask('give backlight 100 70 -').how == 'ok' and len(tv.told) == told, 'what is as it was already is not told again')
            check(p.ask('give mode dolbyHdrCinema dolbyHdrStandard -').lines == ['ok'] and tv.mode['dv'] == 'dolbyHdrCinema', 'its mode is given back')
            tv.deaf.add('backlight')
            s = p.ask('set backlight 40')
            check(s.how == 'error ignored' and p.took < 4, 'one that says yes and does nothing is found out', (s, p.took))
            tv.deaf.clear()
            tv.servers[1].hang_up()
            check(p.ask('set backlight 41').numbers['backlight'][0] == 41, 'IP Control hung up, and it is called again')
            tv.servers[0].hang_up()
            check(p.ask('read').numbers['backlight'][0] == 41, 'it hung up, and it is called again')
            # (and both in the same moment: the program finds the question and the end together, once it waits for either)
            time.sleep(0.1)
            os.kill(p.process.pid, signal.SIGSTOP)
            p.say('read')
            tv.servers[0].hang_up()
            os.kill(p.process.pid, signal.SIGCONT)
            s = State(p.all())
            check(s.numbers['backlight'][0] == 41, 'it hung up as it was asked, and it is called again', s)
            # (a word in its hand: a ping is answered)
            one = next(iter(tv.servers[0].open))
            one.sendall(b'\x89\x03abc')
            time.sleep(0.4)
            check(tv.pongs == [b'abc'], 'a ping is answered', tv.pongs)
            s = p.ask('do off')
            check(s.lines == ['power standby', 'input 0', 'kind -', 'ok'] and tv.power is False, 'off', s)
            check(p.ask('read').rest == {'power': 'standby', 'input': '0', 'kind': '-', 'way': 'good'}, 'it says that it is off')
            check(p.ask('do off').how == 'error cannot' and tv.power is False, 'and off again does not turn it on', tv.told)
        p.ends('lg')
    tv.power = True
    # ---- its key
    p, s = opened('lg', pin, 'nobody')
    check(s.lines == ['error key'] and p.took < 2, 'one that does not know this PC any more', s)
    p.ends('lg')
    before = len(tv.asked)
    p, s = opened('lg', '0' * 64, key)
    check(s.lines == ['error changed'] and len(tv.asked) == before, 'one with another certificate is not told the key', (s, tv.asked[before:]))
    p.ends('lg')
    p, s = opened('lg', '-', key)
    check(s.lines == ['error changed'] and len(tv.asked) == before, 'nor is one that nobody has seen before', s)
    p.ends('lg')
    tv.answers = 'no'
    check(pair('lg')[1] == ['error refused'], 'its owner says no')
    tv.close()
    # ---- an older one, that takes it all from an app, with its sound in another box
    tv = T.Lg(TV, FOLDER, writes=True, code='', sound='external_arc')
    tv.tells = False
    key = pair('lg')[2][1]
    p, s = opened('lg', pin, key)
    check(s.rest['way'] == 'free' and s.numbers['backlight'] == (50, 0, 100, 'may') and s.numbers['volume'] == (12, 0, 100, 'says') and 'expert1' in s.modes['sdr'] and
          s.words['peak'] == ('high', 'off,low,medium,high', 'may'), 'an older lg', s)
    check(s.rest['power'] == 'on' and 'panel' not in s.words and p.ask('set panel off').how == 'error cannot' and not tv.dark, 'one that does not say whether its screen is off is not left without it', s)
    check(tv.told == [('app', 'backlight', 50)] and tv.values['filmMaker']['backlight'] == 50, 'it is only told what it said', tv.told)
    check(p.ask('set mode expert2').words['mode'][0] == 'expert2' and p.ask('set peak low').words['peak'][0] == 'low', 'its mode and its peak')
    check(p.ask('set peak hardly').how == 'error cannot', 'a word that is none of its own')
    p.ends('lg')
    tv.close()


def samsung():
    for n, (port, chunked) in enumerate(((1516, False), (1515, True))):
        tv = T.Samsung(TV, FOLDER, port=port, chunked=chunked)
        pin = T.pin_of(FOLDER, 0)
        asks, out, (its, key), p = pair('samsung')
        check(asks == ['ask press'] and its == pin and key in tv.keys, 'samsung asks its owner once', (asks, out))
        p, s = opened('samsung', pin, key)
        check(s.rest == {'power': 'on', 'input': '2', 'kind': '-', 'can': 'off,input,louder,quieter'} and s.words['mode'] == ('FilmmakerMode', '-', 'may') and
              s.numbers == {'volume': (12, 0, 100, 'may'), 'backlight': (25, 0, 50, 'may'), 'contrast': (45, 0, 50, 'may'), 'black': (0, -5, 5, 'may'), 'colour': (25, 0, 50, 'may'),
                            'sharpness': (0, 0, 20, 'may')} and s.words['tonemap'] == ('on', 'on,off', 'may') and 'peak' not in s.words and set(s.modes) == {'sdr', 'hdr'}, 'samsung says how it is', s)
        asked = tv.asked.count('peakBrightnessControl')
        s = p.ask('set backlight 31')
        check(s.numbers['backlight'][0] == 31 and tv.told == [('backlightControl', 31)], 'its brightness', (s, tv.told))
        check(asked == 1 and tv.asked.count('peakBrightnessControl') == 1, 'what it has not is asked once', tv.asked)
        tv.kind = 'hdr'
        s = p.ask('read')
        check(s.rest['kind'] == 'hdr' and s.words['mode'][0] == 'Movie' and s.numbers['backlight'][0] == 50, 'it shows HDR', s)
        check(p.ask('set mode FilmmakerMode').words['mode'][0] == 'FilmmakerMode' and p.ask('set black -3').numbers['black'][0] == -3, 'its mode and its black level')
        check(p.ask('give black 0 -3 FilmmakerMode').lines == ['ok'] and p.ask('give backlight 20 50 -').lines == ['ok'] and p.ask('give backlight 50 21 -').how == 'error touched' and
              p.ask('give mode Movie FilmmakerMode -').lines == ['ok'] and tv.mode['hdr'] == 'Movie', 'what is given back')
        check(p.ask('set tonemap off').words['tonemap'][0] == 'off' and tv.tone == 'Static', 'its tone mapping')
        check(p.ask('set volume 9').numbers['volume'][0] == 9 and p.ask('do louder').numbers['volume'][0] == 10 and p.ask('set mute on').words['mute'][0] == 'on' and
              p.ask('set input 4').rest['input'] == '4', 'its sound and its input')
        check(p.ask('do off').how == 'ok' and not tv.power, 'off')
        p.ends('samsung')
        tv.power = True
        p, s = opened('samsung', pin, 'another')
        check(s.lines == ['error key'], 'samsung does not know this PC any more', s)
        p.ends('samsung')
        before = len(tv.asked)
        p, s = opened('samsung', '1' * 64, key)
        check(s.lines == ['error changed'] and len(tv.asked) == before, 'samsung with another certificate is not told the key', s)
        p.ends('samsung')
        tv.answers = 'no'
        check(pair('samsung')[1] == ['error refused'], 'the owner of samsung says no')
        tv.close()


def sony():
    tv = T.Sony(TV)
    check(pair('sony', key='11111111')[1] == ['error key'], 'the key is not in it yet')
    asks, out, (its, key), p = pair('sony', key='48213765')
    check(asks == [] and (its, key) == ('-', '48213765'), 'sony, with the key written in it', out)
    p, s = opened('sony', '-', key)
    check(s.rest == {'power': 'on', 'input': '2', 'kind': '-', 'can': 'off,input,louder,quieter'} and s.numbers['volume'] == (12, 0, 100, 'may') and s.numbers['backlight'] == (30, 0, 50, 'may') and
          'black' not in s.numbers and s.words['mode'] == ('custom', '-', 'may') and s.modes['dv'] == tv.MODES and s.words['peak'] == ('low', 'off,low,medium,high', 'may'), 'sony says how it is', s)
    check(p.ask('set backlight 44').numbers['backlight'][0] == 44 and p.ask('set mode cinemaPro').words['mode'][0] == 'cinemaPro' and p.ask('set peak high').words['peak'][0] == 'high', 'its picture')
    check(p.ask('set backlight 40').how == 'ok' and p.ask('give backlight 30 40 cinemaPro').lines == ['ok'] and p.ask('give mode custom cinemaPro -').lines == ['ok'] and tv.mode == 'custom' and tv.values['cinemaPro']['brightness'] == '30',
          'what is given back', tv.values['cinemaPro'])
    check(p.ask('set mode dolbyVision').how == 'error cannot', 'a mode that it did not say')
    check(s.words['panel'] == ('on-low', 'on,on-low,on-high,off', 'may'), 'its panel, with the saving of its owner', s)
    check(p.ask('set panel off').words['panel'][0] == 'off' and tv.saving == 'pictureOff' and tv.power, 'its panel alone')
    check(p.ask('give panel on-low off -').lines == ['ok'] and tv.saving == 'low' and p.ask('set panel dark').how == 'error cannot', 'and it has the saving of before', tv.saving)
    tv.saving = None
    check('panel' not in p.ask('read').words, 'one without it')
    tv.saving = 'off'
    check(p.ask('set volume 30').numbers['volume'][0] == 30 and p.ask('do quieter').numbers['volume'][0] == 29 and p.ask('set mute on').words['mute'][0] == 'on', 'its sound')
    check(p.ask('set input 1').rest['input'] == '1' and tv.told[-1] == ('setPlayContent', {'uri': 'extInput:hdmi?port=1'}), 'its input', tv.told[-1:])
    tv.input = 0
    check(p.ask('read').rest['input'] == '9', 'an app of its own')
    check(p.ask('do off').how == 'ok' and not tv.power, 'off')
    s = p.ask('read')
    check(s.rest == {'power': 'standby', 'input': '0', 'kind': '-', 'can': 'on'}, 'off, and it can be turned on', s)
    check(p.ask('do on').rest['power'] == 'on', 'on')
    p.ends('sony')
    tv.close()


def google():
    tv = T.Google(TV, FOLDER)
    asks, out, (its, key), p = pair('google', code=lambda n: 'ZZ' + tv.shown[2:] if n == 1 else '%02X' % (int(tv.shown[:2], 16) ^ 1) + tv.shown[2:] if n == 2 else tv.shown.lower())
    check(asks == ['ask code', 'ask again', 'ask again'] and its == T.pin_of(FOLDER, 0) and key and len(key) > 2000, 'google shows a code, and one that was not copied well is seen here', (asks, out))
    p, s = opened('google', its, key)
    check(s.rest == {'power': 'on', 'input': '0', 'kind': '-', 'can': 'off,input,louder,quieter,hush'} and s.numbers == {'volume': (12, 0, 100, 'says')} and s.words == {'mute': ('off', 'on,off', 'says')}, 'google says how it is', s)
    check(p.ask('do louder').numbers['volume'][0] == 13 and p.ask('do quieter').numbers['volume'][0] == 12 and p.ask('do hush').words['mute'][0] == 'on', 'its sound')
    check(p.ask('set input 3').how == 'ok' and tv.told[-1] == (245, 3) and tv.input == 3, 'its input', tv.told)
    check(p.ask('set volume 20').how == 'error cannot', 'a volume, all at once')
    one = tv.remotes[-1]
    tv.say(one, T.field(8, T.field(1, 41)))
    time.sleep(0.4)
    check(('there', 41) in tv.asked, 'it is told that there is still somebody', tv.asked)
    check(p.ask('do off').how == 'ok' and not tv.power, 'off')
    presses = len(tv.told)
    check(p.ask('do off').how == 'error cannot' and len(tv.told) == presses and p.ask('do on').rest['power'] == 'on', 'the button of both is only pressed when it does what is wanted', tv.told)
    tv.hang_up()
    check(p.ask('read').rest.get('power') == 'on', 'it hung up, and it is called again')
    p.ends('google')
    p, s = opened('google', its, key[:-8] + 'AAAAAAAA')
    check(s.lines == ['error key'], 'a key that is broken', s)
    p.ends('google')
    tv.keys.clear()
    p, s = opened('google', its, key)
    check(s.lines == ['error key'], 'google does not know this PC any more', s)
    p.ends('google')
    check(pair('google', code=lambda n: 'A1B2C3' if tv.shown[:2] != 'A1' else 'A2B2C3')[1] == ['error refused'], 'somebody who does not see the code')
    tv.close()


def roku():
    tv = T.Roku(TV)
    asks, out, (its, key), p = pair('roku')
    check((asks, its, key) == ([], '-', '-'), 'roku needs nothing', out)
    p, s = opened('roku', '-', '-')
    check(s.rest == {'power': 'on', 'input': '2', 'kind': '-', 'can': 'off,input,louder,quieter,hush'} and not s.numbers and not s.words, 'roku says how it is', s)
    check(p.ask('set input 1').rest['input'] == '1' and p.ask('do louder').how == 'ok' and p.ask('do hush').how == 'ok', 'its input and its sound')
    check(p.ask('do off').how == 'ok' and p.ask('read').rest == {'power': 'standby', 'input': '0', 'kind': '-', 'can': 'on'} and p.ask('do on').rest['power'] == 'on', 'off and on')
    check(tv.told == [('POST', k) for k in ('InputHDMI1', 'VolumeUp', 'VolumeMute', 'PowerOff', 'PowerOn')], 'its buttons', tv.told)
    tv.lets = False
    check(p.ask('do louder').how == 'error refused', 'one whose menu says no')
    p.ends('roku')
    tv.close()


def brands():
    for each in (lg, samsung, sony, google, roku):
        each()


# ------------------------------------------------------------------------------------------------- what they should not do

def ready(brand):
    """one of a brand that knows this PC, and how it is opened"""
    tv = T.ALL[brand](TV, FOLDER)
    _, _, (pin, key), _ = pair(brand, key='48213765' if brand == 'sony' else '-', code=lambda n: tv.shown)
    return tv, pin, key, 'AB12CD34' if brand == 'lg' else '-'


ERRORS = {'error ' + w for w in 'unreachable silent other changed key refused late cannot ignored code nocode'.split()}
LINE = re.compile(r'power (on|standby|unknown)|input [0-49]|kind (sdr|hdr|dv|-)|way (free|wanted|good|wrong|closed)|'
                  r'number (volume|backlight|contrast|black|colour|sharpness) -?\d+ -?\d+ \d+ (may|says)|word (mute|mode|peak|tonemap|panel) [\w-]{1,39} [\w,-]+ (may|says)|'
                  r'modes (sdr|hdr|dv) [\w,-]+|can [a-z,]+|ok')


def faults(rounds):
    # ---- the player's side
    for line in ('', 'open', 'open lg', 'open lg %s' % TV, 'open lg %s a b c d' % TV, 'open lg %s a"b c -' % TV, 'pair lg %s a}b' % TV, 'seek', 'seek 0', 'seek 99999', 'read', 'x' * 5000, 'open lg\t%s a b c' % TV):
        p = Program(line)
        said = p.all()
        p.socket.close()
        check(p.process.wait(5) in (0, 1) and said[-1] in ('(gone)', 'error address', 'error brand', 'error changed'), 'a line that is none: ' + line[:30], said)
    for address in ('203.0.113.5', '127.0.0.1', '8.8.8.8', '224.0.0.251', '192.168.77', 'television', '::1'):
        check(Program('open lg %s %s k -' % (address, '0' * 64)).all() == ['error address'], address + ' is no address of a home')
    check(Program('open philips %s - - -' % TV).all() == ['error brand'], 'a brand that is none')

    # ---- nobody, and one that takes it and says nothing
    for brand in T.ALL:
        p, s = opened(brand, '0' * 64, 'k.k', '-', '192.168.77.250')
        check(s.lines in (['error unreachable'], ['error key']) and p.took < 4, 'nobody at that address: ' + brand, (s, p.took))
        p.ends(brand)
    for brand, port in (('lg', 3001), ('samsung', 1516), ('sony', 80), ('roku', 8060)):
        mute = T.Server(TV, port, T.until_gone)
        p, s = opened(brand, '0' * 64, 'k', '-')
        check(s.how == 'error silent' and p.took < 11, 'one that says nothing: ' + brand, (s, p.took))
        p.ends(brand)
        mute.close()

    # ---- the player goes away in the middle of it
    for brand in T.ALL:
        tv, pin, key, code = ready(brand)
        tv.slow = 0.5
        p = Program('open %s %s %s %s %s' % (brand, TV, pin, key, code))
        time.sleep(0.8)
        start = time.monotonic()
        p.ends(brand + ' without the player')
        check(time.monotonic() - start < 1, 'it ends with the player: ' + brand)
        tv.close()
    tv = T.Lg(TV, FOLDER, answers='never')
    p = Program('pair lg ' + TV + ' -')
    check(p.line() == 'ask press', 'it asks')
    start = time.monotonic()
    p.ends('while its owner thinks')
    check(time.monotonic() - start < 1, 'at once')
    tv.close()

    # ---- one that hangs up at every place, one that never ends, one that sends too much, and one that says anything
    rand = random.Random(1)

    def broken(data):
        b = bytearray(data)
        how = rand.randrange(8)
        for _ in range(rand.choice((1, 1, 2, 4, 16)) if b else 0):
            at = rand.randrange(len(b)) if b else 0
            if how == 0:
                b[at] = rand.randrange(256)
            elif how == 1:
                b[at] ^= 1 << rand.randrange(8)
            elif how == 2:
                del b[at:at + rand.randrange(1, 30)]
            elif how == 3:
                b[at:at] = b[at:at + rand.randrange(1, 300)]
            elif how == 4:
                b[at:at] = rand.choice((b'"', b'{', b'[' * 100, b'\\u', b'\xff\xff', b'%s%n', b'\0', b'-99999999999', b'\x80' * 12, b'\r\n\r\n'))
            elif how == 5:
                b = b[:at]
            elif how == 6:
                m = re.search(rb'\d+', bytes(b[at:]))
                if m:
                    b[at + m.start():at + m.end()] = rand.choice((b'-1', b'65535', b'4294967296', b'99999999999999999999', b''))
            if not b:
                break
        return bytes(b) + (b'A' * 200000 if how == 7 else b'')
    for brand in T.ALL:
        tv, pin, key, code = ready(brand)
        seen = set()
        for n in range(rounds):
            skip = [rand.randrange(12)]

            def twist(data):
                skip[0] -= 1
                return data if skip[0] > 0 else broken(data)
            tv.twist = twist
            tv.power, tv.input = True, 2
            p, s = opened(brand, pin, key, code)
            check(s.how == 'ok' or s.how in ERRORS, brand + ' says anything', s)
            check(all(LINE.fullmatch(line) for line in s.lines[:-1]), brand + ' says anything, and the player is told nothing else', s)
            if s.how == 'ok':
                p.say(rand.choice(('read', 'set backlight 30', 'set volume 5', 'do louder', 'set input 1', 'set mode cinema')))
                s = State(p.all())
                check(s.how == 'ok' or s.how in ERRORS, brand + ' says anything once it is open', s)
                check(all(LINE.fullmatch(line) for line in s.lines[:-1]), brand + ' says anything once it is open, and the player is told nothing else', s)
            seen.add(s.how)
            check(p.took < 11, brand + ' does not keep it', p.took)
            p.ends(brand + ' says anything (%d)' % n)
        if rounds >= 50:
            check(len(seen) >= 3, brand + ' was broken in more than one way', seen)
        tv.close()

    # ---- while it is being known, with anything in its answers
    for brand in ('lg', 'samsung', 'google'):
        tv = T.ALL[brand](TV, FOLDER)
        for n in range(max(1, rounds // 4)):
            skip = [rand.randrange(6)]

            def twist(data):
                skip[0] -= 1
                return data if skip[0] > 0 else broken(data)
            tv.twist = twist
            out = pair(brand, code=lambda n: tv.shown or 'A1B2C3')[1]
            check(out[-1] in ERRORS or (len(out) == 2 and re.fullmatch(r'paired [0-9a-f]{64} [\w.:+/=-]+', out[0])), brand + ' says anything as it is being known', out)
        tv.close()

    # ---- a key that would end the text that it goes in
    tv = T.Lg(TV, FOLDER)
    real = tv.text
    tv.text = lambda one, m: real(one, dict(m, payload=dict(m['payload'], **{'client-key': 'a","x":"b'})) if m['type'] == 'registered' else m)
    check(pair('lg')[1] == ['error other'], 'a key with what is not of a key')
    tv.close()


# ------------------------------------------------------------------------------------------------------------- who there is

def seek():
    D = T.DESCRIBED
    there = [T.Announces('192.168.77.%d' % n, *D[b]) for n, b in enumerate(('lg', 'samsung', 'sony', 'roku'), 11)]
    kind, port, page = D['lg']
    there += [
        T.AnnouncesGoogle('192.168.77.15', 'Living room TV', '11:22:33:44:55:66'),
        T.AnnouncesGoogle('192.168.77.13', 'BRAVIA XR'),  # (Sony's has both, and is said once)
        T.Announces('192.168.77.16', kind, port, page, location='http://203.0.113.5:%d/description.xml' % port),
        T.Announces('192.168.77.17', 'urn:schemas-upnp-org:device:MediaRenderer:1', 8080, T.description('Denon', 'Denon AVR-X3800H', 'AVR', 'x')),
        T.Announces('192.168.77.18', 'urn:schemas-upnp-org:device:MediaRenderer:1', 8080, T.description('LG Electronics', 'LG DSP9YA sound bar', 'DSP9YA', 'x')),
        T.Announces('192.168.77.19', kind, 8080, T.description('LG Electronics', '[LG] webOS TV [B]\u202etxet\u202c[/B]', 'x', 'a b')),
    ]
    away = T.Server('203.0.113.5', port, lambda one: one.recv(10))
    p = Program('seek 2500')
    out = p.all()
    check(sorted(out[:-1]) == ['found google 192.168.77.15 11:22:33:44:55:66 Living room TV', 'found lg 192.168.77.11 aaaa-1 webOS TV OLED65C5ELB', 'found lg 192.168.77.19 - webOS TV (B) txet (/B)',
                               'found roku 192.168.77.14 dddd-4 Kitchen', 'found samsung 192.168.77.12 bbbb-2 Living & dining', 'found sony 192.168.77.13 cccc-3 BRAVIA XR'] and out[-1] == 'ok', 'who there is', out)
    check(2.3 < p.took < 3.5, 'for as long as it is told', p.took)
    check(away.came == 0, 'and nobody out of the home is asked', away.came)
    p.ends('seeking')
    p = Program('look 192.168.77.12')
    out = p.all()
    check(out == ['found samsung 192.168.77.12 bbbb-2 Living & dining', 'ok'], 'the one at an address', out)
    p.ends('looking')
    # ---- by the door that each one has
    tv = T.Sony('192.168.77.10')
    p = Program('look 192.168.77.10')
    out = p.all()
    check(out == ['found sony 192.168.77.10 - Sony BRAVIA', 'ok'], 'one that does not say itself', out)
    tv.close()
    tv = T.Lg('192.168.77.10', FOLDER)
    check(Program('look 192.168.77.10').all() == ['found lg 192.168.77.10 - LG', 'ok'], 'one of LG that does not say itself')
    tv.close()
    check(Program('look 192.168.77.17').all() == ['error other'], 'one that is no television')


# ------------------------------------------------------------------------------------------------------- the player's side

def player(program):
    """Kodi's own (xbmc/network/TvLink.cpp, TvPlan.h, TvStore.cpp) with this program, each connection with one, as systemd does it"""
    path = FOLDER + '/tv.sock'
    listens = socket.socket(socket.AF_UNIX)
    listens.bind(path)
    listens.listen(4)

    def serve():
        while True:
            try:
                one = listens.accept()[0]
            except OSError:
                return
            subprocess.Popen([PROGRAM], stdin=one, stdout=subprocess.DEVNULL, close_fds=True)
            one.close()
    threading.Thread(target=serve, daemon=True).start()

    def starts(*what):
        return subprocess.Popen([program, what[0], path] + [str(w) for w in what[1:]], stdin=subprocess.PIPE, stdout=subprocess.PIPE, stderr=subprocess.PIPE, text=True)

    def ends(p, last=''):
        out, wrong = p.communicate(last, timeout=60)
        check(p.returncode == 0 and not wrong, 'the player ends well', (p.returncode, wrong[:400]))
        return out.strip()

    # ---- known, a film, and as it was; and Kodi that goes down in the middle of one
    for brand, kinds, light, code, key in (('lg', (('sdr', 'cinema'), ('dv', 'dolbyHdrStandard')), 'backlight', 'AB12CD34', '-'), ('samsung', (('sdr', 'Movie'), ('hdr', 'FilmmakerMode')), 'backlight', '-', '-'),
                                           ('sony', (('sdr', 'cinemaPro'),), 'brightness', '-', '48213765')):
        tv, store = T.ALL[brand](TV, FOLDER), FOLDER + '/' + brand
        said = ends(starts('pair', store, brand, TV, key, code))
        check(said == ('ok' if brand == 'sony' else 'press\nok'), brand + ' is known', said)
        kept = open(store + '/television').read()
        check('input 2\n' in kept and (brand == 'sony' or any(k in kept for k in tv.keys)), 'and kept', kept)

        def how():
            return repr((tv.mode, {m: {k: str(x) for k, x in v.items()} for m, v in tv.values.items()}))

        def shown(kind):
            mode = tv.mode if brand == 'sony' else tv.mode[kind]
            return mode, int(tv.values[(kind, mode) if brand == 'samsung' else mode][light])
        was = how()
        for kind, mode in kinds:
            if brand != 'sony':
                tv.kind = kind
            p = starts('film', store, kind, mode, 47)
            check(p.stdout.readline() == 'ok\n' and shown(kind) == (mode, 47), '%s, a film of %s' % (brand, kind), shown(kind))
            check('change 2 %s mode - ' % kind in open(store + '/television').read(), 'it is written down', open(store + '/television').read()[-300:])
            check(ends(p) == 'ok' and how() == was, 'and it is as it was: %s, %s' % (brand, kind), (how(), was))
            check('change' not in open(store + '/television').read(), 'and nothing is left written down')
            p = starts('film', store, kind, mode, 47)
            p.stdout.readline()
            ends(p, 'dies\n')
            check(how() != was, 'the player goes down in the middle of one')
            check(ends(starts('menus', store, kind)) == 'ok' and how() == was, 'and it is given back when it is there again: %s, %s' % (brand, kind), (how(), was))
        tv.close()
        check(ends(starts('menus', store, 'sdr')) == 'unreachable', 'one that is not there')
    # ---- with a code that the television shows
    tv = T.Google(TV, FOLDER)
    p = starts('pair', FOLDER + '/google', 'google', TV, '-', '-')
    check(p.stdout.readline() == 'code\n', 'its code is asked for')
    p.stdin.write('ZZ1234\n')
    p.stdin.flush()
    check(p.stdout.readline() == 'again\n', 'once more')
    check(ends(p, tv.shown + '\n') == 'ok', 'google is known')
    tv.close()
    # ---- who there is
    kind, port, page = T.DESCRIBED['lg']
    there = [T.Announces('192.168.77.11', kind, port, page), T.AnnouncesGoogle('192.168.77.15', 'Living room TV', '11:22:33:44:55:66')]
    said = ends(starts('seek', 1500))
    check(sorted(said.split('\n')) == ['google 192.168.77.15 11:22:33:44:55:66 Living room TV', 'lg 192.168.77.11 aaaa-1 webOS TV OLED65C5ELB', 'ok'], 'who there is, to the player', said)
    check(ends(starts('look', '192.168.77.11')) == 'lg webOS TV OLED65C5ELB', 'and the one at an address')
    for x in there:
        x.close()
    listens.close()


T.make_certificates(FOLDER)
try:
    if WHAT == 'brands':
        brands()
    elif WHAT == 'faults':
        faults(int(sys.argv[3]) if sys.argv[3:] else 40)
    elif WHAT == 'seek':
        seek()
    elif WHAT == 'player':
        player(sys.argv[3])
    else:
        sys.exit('brands | faults [<rounds>] | seek | player <player_test>')
finally:
    shutil.rmtree(FOLDER)
print('%s: %d failed of %d checks' % ('FAILED' if bad else 'PASSED', bad, checks))
sys.exit(1 if bad else 0)
