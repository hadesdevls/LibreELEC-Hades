# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-meter with a fake meter at its other end: a socket for what the player says to it, and one for its USB.
import errno
import os
import socket
import struct
import subprocess
import sys
import threading
import time

ETIMEDOUT, EPIPE, ENODEV, EOVERFLOW = (-getattr(errno, e) for e in ('ETIMEDOUT', 'EPIPE', 'ENODEV', 'EOVERFLOW'))


class Usb(threading.Thread):
    """serves the transfers of test_usb.c. A second of the meter lasts `speed` seconds."""

    def __init__(self, end, meter, speed=0.0):
        super().__init__(daemon=True)
        self.end, self.meter, self.speed = end, meter, speed
        self.waiting = []  # (ready at, bytes) that nobody has read yet
        self.halted = False
        self.gone = False
        self.asked = 0

    def exact(self, size):
        out = b''
        while len(out) < size:
            more = self.end.recv(size - len(out))
            if not more:
                raise EOFError
            out += more
        return out

    def run(self):
        try:
            while True:
                what, kind, request, _, value, index, size, wait = struct.unpack('<4B2H2I', self.exact(16))
                data = b'' if kind & 0x80 or what == ord('d') else self.exact(size)
                result, body = self.one(chr(what), kind, request, value, index, size, wait, data)
                self.end.sendall(struct.pack('<i', result) + body)
        except (EOFError, OSError):
            pass

    def pause(self, seconds, milliseconds):
        """waits for something that is ready in so many seconds: False, it was not before the time was up"""
        there = seconds <= milliseconds / 1000.0
        time.sleep(self.speed * min(seconds, milliseconds / 1000.0))
        return there

    def one(self, what, kind, request, value, index, size, wait, data):
        good = lambda body: (len(body), body)
        if what == 'd':
            return good((self.meter.device() + self.meter.config())[:size])
        if what == 'k':
            busy = self.meter.busy
            self.meter.busy = max(0, busy - 1)
            return -errno.EBUSY if busy else 0, b''
        if self.gone:
            return ENODEV, b''
        if what == 'r':
            self.waiting, self.halted = [], False
            return 0, b''
        if what == 'h':
            self.halted = False
            return 0, b''
        if what == 'c':
            answer = self.meter.control(kind, request, value, index, size, data)
            if answer is None:
                return EPIPE, b''
            if answer == 'gone':
                self.gone = True
                return ENODEV, b''
            if answer == 'silent':
                self.pause(1e9, wait)
                return ETIMEDOUT, b''
            if self.meter.later:
                # (who asked waits by itself for as long as the first one takes, and reads after that)
                self.waiting += [(0.0 if s < 60.0 else s, b) for s, b in self.meter.later]
                self.meter.later = []
            if len(answer) > size:
                return EOVERFLOW, b''
            return good(answer[:size]) if kind & 0x80 else (size, b'')
        if self.halted:
            return EPIPE, b''
        if kind == 0x01:
            self.asked += 1
            answer = self.meter.out(data)
            if answer == 'gone':
                self.gone = True
                return ENODEV, b''
            if answer == 'stall':
                self.halted = True
                return EPIPE, b''
            if answer is not None:
                self.waiting.append(answer)
            return len(data), b''
        if not self.waiting:
            self.pause(1e9, wait)
            return ETIMEDOUT, b''
        seconds, body = self.waiting[0]
        if not self.pause(seconds, wait):
            self.waiting[0] = (seconds - wait / 1000.0, body)
            return ETIMEDOUT, b''
        self.waiting.pop(0)
        if len(body) > size:
            return EOVERFLOW, b''  # (more than was asked for: the kernel says so, and gives none of it)
        return good(body)


# (made up: no meter in the world opens with any of them, and those that are not there are opened by the n-th that comes)
CODES = b''.join(b'disppro unk %08x %08x\n' % (0x10101010 * i, 0x01010101 * i) for i in range(1, 6)) + b'munkdisp unk 0badc0de 00c0ffee\n'


class Program:
    """hades-meter: say() a line, and hear() the answer"""

    def __init__(self, path, meter, speed=0.0, environment=None):
        self.end, theirs = socket.socketpair()
        usb, device = socket.socketpair()
        os.set_inheritable(device.fileno(), True)
        env = dict(environment or os.environ, HADES_METER_TEST_USB=str(device.fileno()) if meter else '-1')
        self.process = subprocess.Popen([path], stdin=theirs, stdout=theirs, stderr=subprocess.PIPE, env=env,
                                        pass_fds=(device.fileno(),))
        theirs.close()
        device.close()
        self.usb = Usb(usb, meter, speed) if meter else None
        self.held = usb
        if self.usb:
            self.usb.start()
        self.file = self.end.makefile('rb')
        self.end.settimeout(60)
        self.greeting = self.hear()

    def say(self, line, data=b''):
        self.end.sendall(line.encode() + b'\n' + data)

    def hear(self):
        """'' once it has ended"""
        try:
            return self.file.readline().decode('ascii').rstrip('\n')
        except ConnectionResetError:
            return ''

    def ask(self, line, data=b''):
        try:
            self.say(line, data)
        except (BrokenPipeError, ConnectionResetError):
            return ''
        return self.hear()

    def codes(self, data=CODES):
        return self.ask('codes %d' % len(data), data)

    def types(self):
        self.say('types')
        out = []
        while True:
            line = self.hear()
            if not line.startswith('type '):
                return out, line
            out.append(tuple(line.split(' ', 3)[1:]))

    def xyz(self, line='read'):
        answer = self.ask(line)
        if not answer.startswith(('xyz ', 'lux ')):
            return answer
        return [float(v) for v in answer.split()[1:-1]]

    def close(self, wait=10):
        """what it ended with, and what it wrote as an error"""
        self.file.close()
        self.end.close()
        try:
            code = self.process.wait(wait)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()
            code = 'it did not end'
        text = self.process.stderr.read().decode(errors='replace')
        self.process.stderr.close()
        self.held.close()
        return code, text


class Screen:
    """what the meter looks at"""

    def __init__(self, display=None):
        self.display, self.covered, self.ambient, self.room = display, False, False, 0.0

    def light(self):
        return self.display.light()


class Checks:
    def __init__(self):
        self.bad = self.good = 0

    def __call__(self, name, good, more=''):
        self.good, self.bad = self.good + bool(good), self.bad + (not good)
        print('%s: %s%s' % ('ok' if good else 'FAIL', name, '' if good or more == '' else ': %s' % (more,)), flush=True)
        return good

    def end(self):
        print('%s: %d failed of %d checks' % ('FAILED' if self.bad else 'PASSED', self.bad, self.good + self.bad))
        sys.exit(1 if self.bad else 0)
