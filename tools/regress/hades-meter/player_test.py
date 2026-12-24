# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The calibration of the player (player_test.cpp) with hades-meter, each of the meters, and a display made of spectra.
# Usage: player_test.py HADES-METER PLAYER-TEST FOLDER [short]
import os
import re
import socket
import subprocess
import sys
import threading
from concurrent.futures import ThreadPoolExecutor

import physics
from bench import Checks, Screen, Usb
from fake_meters import METERS

meter_program, player, folder = sys.argv[1:4]
short = 'short' in sys.argv[4:]
check = Checks()


class Bench:
    """a display that has its white off, and what systemd does: each connection has a hades-meter of its own"""

    def __init__(self, name, model, kind, gone_at=0):
        self.path = os.path.join(folder, name)
        self.model, self.gone_at = model, gone_at
        self.screen = Screen(physics.Display(kind, peak=150.0, black=0.02))
        self.gains, self.gammas = (1.0, 0.94, 0.86), (2.3, 2.2, 2.12)
        self.started, self.wrong = 0, []
        self.sockets = [self.listen('.meter', self.meter), self.listen('.display', self.display)]

    def listen(self, end, what):
        at = self.path + end
        if os.path.exists(at):
            os.unlink(at)
        s = socket.socket(socket.AF_UNIX)
        s.bind(at)
        s.listen(4)

        def serve():
            while True:
                try:
                    one, _ = s.accept()
                except OSError:
                    return
                what(one)
        threading.Thread(target=serve, daemon=True).start()
        return s

    def meter(self, one):
        self.started += 1
        usb, device = socket.socketpair()
        meter = METERS[self.model](self.screen)
        served = Usb(usb, meter)
        if self.gone_at and self.started == 1:
            # (it is pulled out in the middle)
            out, count = meter.out, [0]

            def until(data):
                count[0] += 1
                return 'gone' if count[0] > self.gone_at else out(data)
            meter.out = until
        served.start()
        env = dict(os.environ, HADES_METER_TEST_USB=str(device.fileno()))
        with one, device:
            p = subprocess.Popen([meter_program], stdin=one, stdout=one, stderr=subprocess.PIPE, env=env, pass_fds=(device.fileno(),))

        def end():
            text = p.stderr.read().decode(errors='replace')
            if p.wait() or text:
                self.wrong.append((p.returncode, text[-600:]))
            usb.close()
        threading.Thread(target=end, daemon=True).start()

    def display(self, one):
        file = one.makefile('r')
        for line in file:
            words = line.split()
            if words[0] == 'show':
                self.screen.display.rgb = tuple(k * min(max(float(v), 0.0), 1.0) ** g for k, v, g in zip(self.gains, words[1:], self.gammas))
                one.sendall(('%.9g %.9g %.9g\n' % tuple(physics.xyz(self.screen.light()))).encode())
            else:
                self.screen.covered = words[0] == 'cover'
                one.sendall(b'ok\n')
        one.close()

    def run(self, told, colours):
        try:
            p = subprocess.run([player, self.path + '.meter', self.path + '.display', told, str(colours), '150'], capture_output=True, timeout=280)
            text = p.stdout.decode() + p.stderr.decode()
        except subprocess.TimeoutExpired:
            text = 'it did not end'
        for s in self.sockets:
            s.close()
        found = re.search(r'result (\S+) (\S+) kind (\S+) kept (\d+) readings (\d+) recovered (\d+) before (\S+) after (\S+) greys (\S+) own (\S+) (\S+)', text)
        return (found.groups() if found else None), text[-800:] + str(self.wrong)


def calibrated(name, model, kind, told, taken, most, colours=60, gone_at=0, greys=False):
    """greys: what it does is only for them, and `most` is of them"""
    bench = Bench(name, model, kind, gone_at)
    found, text = bench.run(told, colours)
    good = found and found[0] == 'done' and found[2] == taken and found[3] == ('10' if greys else '11') and \
        int(found[5]) == (1 if gone_at else 0) and float(found[8 if greys else 7]) < most < float(found[6]) and \
        float(found[7]) < float(found[6]) and not bench.wrong
    check('%s on a display of %s, told that it is %s%s: %s' % (
        model, kind, told, ', and pulled out in the middle' if gone_at else '',
        'from %s to %s of the truth, its greys %s, with %s readings' % (found[6], found[7], found[8], found[4]) if found else 'nothing'), good, text)
    if found and greys:
        check('... and nothing but its greys: from %s to %s of its own white' % found[9:11], float(found[10]) < 1.5 and float(found[9]) > 3.0)
    return float(found[7]) if found else 99.0


with ThreadPoolExecutor(6) as pool:
    jobs = {}
    for name, args in {
        'pro': ('i1d3', 'laser', 'laser', 'laser', 6.0),
        'pro-any': ('i1d3', 'laser', 'any', 'any', 20.0),
        **({} if short else {
            'pro-b': ('i1d3-b', 'oled', 'oled', 'oled', 1.0),
            'qd': ('i1d3', 'qd-oled', 'qd-oled', 'qd-oled', 4.0),
            '3': ('spyder3', 'qd-oled', 'any', 'any', 5.0, 60, 0, True),
            '5': ('spyder5', 'oled', 'oled', 'oled', 2.0),
            '4': ('spyder4', 'laser', 'laser', 'laser', 6.0),
            'x': ('spyderx', 'lcd', 'lcd', 'lcd', 3.0),
            'x2': ('spyderx2', 'lcd', 'lcd', 'lcd', 3.0),
            '2024': ('spyder2024', 'lcd', 'lcd', 'lcd', 3.0),
            'hug': ('colorhug', 'lcd', 'lcd', 'lcd', 5.0),
            'hug2': ('colorhug2', 'lcd', 'lcd', 'lcd', 5.0)}),
    }.items():
        jobs[name] = pool.submit(calibrated, name, *args)
    if not short:
        jobs['pulled'] = pool.submit(calibrated, 'pulled', 'i1d3', 'oled', 'oled', 'oled', 1.5, gone_at=300)
for job in jobs.values():
    job.result()
check('saying what the display is makes it better', jobs['pro'].result() < 0.6 * jobs['pro-any'].result())
check.end()
