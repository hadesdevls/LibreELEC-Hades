# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Meters that are not there: what each answers to what is written to it, byte by byte.
#
# The ColorHug and the ColorHug2 are made from their own firmware (github.com/hughski/colorhug1-firmware and
# colorhug2-firmware: usb_config.h and usb_descriptors.c for what USB sees, firmware.c for each command, ColorHug.h for
# the numbers of the commands and of the errors): a source that is not the driver. Of the others there is no other
# source that is public than ArgyllCMS's drivers and documents, so what these say of them is that hades-meter does with
# them what ArgyllCMS does, not that a real one answers this way.
#
# A meter is asked with out(bytes) and answers with (seconds that it took, bytes) for its endpoint 0x81, or None for
# nothing at all. The Spyder 3, 4 and 5 are asked by control requests: what they have to say after one is in `later`.
import math
import random
import struct
import threading
import zlib

import physics


def config(interfaces):
    """a configuration descriptor: (class, subclass, protocol, extra, ((address, attributes, packet, interval), ...))"""
    body = b''
    for number, (cls, sub, protocol, extra, endpoints) in interfaces:
        body += struct.pack('<9B', 9, 4, number, 0, len(endpoints), cls, sub, protocol, 0) + extra
        for address, attributes, packet, interval in endpoints:
            body += struct.pack('<4BHB', 7, 5, address, attributes, packet, interval)
    return struct.pack('<2BH5B', 9, 2, 9 + len(body), len(interfaces), 1, 0, 0x80, 50) + body


def device(vendor, product, cls=0):
    return struct.pack('<2BH4B3H4B', 18, 1, 0x0200, cls, 0, 0, 64, vendor, product, 0x0100, 1, 2, 0, 1)


HID = struct.pack('<2BH2BBH', 9, 0x21, 0x0111, 0, 1, 0x22, 29)
HID_REPORT = bytes((0x06, 0x00, 0xff, 0x09, 0x01, 0xa1, 0x01, 0x19, 0x01, 0x29, 0x40, 0x15, 0x00, 0x26, 0xff, 0x00, 0x75,
                    0x08, 0x95, 0x40, 0x81, 0x02, 0x19, 0x01, 0x29, 0x40, 0x91, 0x02, 0xc0))


class Meter:
    vendor = product = 0
    noise = 0.0
    busy = 0  # how many times it is another program's when it is asked for

    def __init__(self, screen, seed=1):
        self.screen = screen  # anything with light(), and .covered and .room
        self.random = random.Random(seed)
        self.lock = threading.Lock()
        self.later = []  # (seconds, bytes) for the endpoint 0x81, after a control request

    def seen(self, sensor):
        """what a sensor sees of the screen"""
        if getattr(self.screen, 'covered', False):
            return 0.0
        value = physics.through(sensor, self.screen.light())
        return max(0.0, value * (1.0 + self.random.gauss(0.0, self.noise))) if self.noise else value

    def control(self, kind, request, value, index, length, data):
        """bytes for what is read; b'' for what is written; None: it does not know it (a stall)"""
        if kind == 0x80 and request == 6:
            what = value >> 8
            if what == 1:
                return self.device()[:length]
            if what == 2:
                return self.config()[:length]
            if what == 3:
                text = ('\u0409' if (value & 0xff) == 0 else type(self).__name__).encode('utf-16le')
                return (bytes((2 + len(text), 3)) + text)[:length]
            return None
        if kind == 0x81 and request == 6 and value >> 8 == 0x22:
            return HID_REPORT[:length]
        if kind == 0x80 and request == 0:
            return b'\0\0'[:length]
        if kind == 0x21:
            return b''  # (HID: SET_IDLE, SET_PROTOCOL)
        return None

    def device(self):
        return device(self.vendor, self.product)


class I1d3(Meter):
    """i1Display Pro, "A-02" with an old firmware; aio: a "B" one"""
    vendor, product = 0x0765, 0x5020

    def __init__(self, screen, seed=1, aio=False, key=0, kind=1, revision=None):
        super().__init__(screen, seed)
        self.aio, self.kind = aio, kind
        self.key = key  # the answer that opens it: 0, none is asked for; n, the n-th; -1, no one
        self.tries, self.answers, self.locked = 0, [], key != 0
        # Hz for each W/m2/sr/nm, times nm
        self.sensors = [[90000.0 * v for v in s[:351]] + [0.0] * 50 for s in physics.SENSORS]
        self.black = [0.05, 0.11, 0.08]  # Hz
        self.revision = revision or (b'B-01' if aio else b'A-02')
        self.internal, self.external = self.memory()
        self.light_ms = 0

    def config(self):
        return config([(0, (3, 0, 0, HID, ((0x81, 3, 64, 1), (0x01, 3, 64, 1))))])

    def memory(self):
        internal = bytearray(256)
        for i in range(3):
            struct.pack_into('<I', internal, 4 + 4 * i, int(self.black[i] * 6e6 + 0.5))
        internal[0x10:0x10 + 19] = b'I1-11.D-01.123456.0'
        internal[0x2c:0x2c + 4] = self.revision
        external = bytearray(8192)
        struct.pack_into('<Q', external, 0x1e, 0x01cd0000)
        for j, sensor in enumerate(self.sensors):
            struct.pack_into('<351f', external, 0x26 + j * 351 * 4, *sensor[:351])
        struct.pack_into('<351f', external, 0x10bc, *([0.35] * 351))
        self.sign(external)
        return internal, external

    @staticmethod
    def sign(external):
        struct.pack_into('<H', external, 2, sum(external[4:0x179a]) & 0xffff)

    def hertz(self, channel):
        scale = 1e-3 * (0.35 if getattr(self.screen, 'ambient', False) else 1.0)
        return self.black[channel] + scale * self.seen(self.sensors[channel])

    def out(self, data):
        if len(data) != 64:
            return 0.0, self.answer(1, data[0] if data else 0)
        major, minor = data[0], data[1]
        a = lambda payload=b'', status=0: self.answer(status, major, payload)
        if major == 0x00:
            text = {0x00: b'i1Display3 ', 0x10: b'i1Display3', 0x12: b'v2.28' if self.aio else b'v1.03', 0x13: b'11Jan11'}
            if minor in text:
                return 0.0, a(text[minor])
            if minor == 0x01:
                return 0.0, a(b'\0' + struct.pack('<H', 5))
            if minor == 0x11:
                return 0.0, a(b'\0' + struct.pack('<H', self.kind))
            if minor == 0x20:
                return 0.0, a(bytes((0, 1 if self.locked else 0)))
            if minor == 0x31 and self.aio:
                return 0.0, a(b'\0' + struct.pack('<H', 0x21c))
            return 0.0, a(status=0x80)
        if major == 0x10:
            return 0.0, self.answer(0, 0, b'\x21') if self.aio else a(status=0x80)
        if major == 0x01:
            clocks, = struct.unpack_from('<I', data, 1)
            counts = [int(2 * self.hertz(c) * clocks / 12e6) for c in range(3)]
            return clocks / 12e6, a(struct.pack('<3I', *(min(v, 0xffffffff) for v in counts)))
        if major == 0x02:
            return self.period(struct.unpack_from('<3H', data, 1), data[7], a)
        if major == 0x04 and self.aio:
            clocks, = struct.unpack_from('<I', data, 1)
            counts, times, longest = [], [], 0.0
            for c in range(3):
                # an edge more than the whole ones of the time, and the time to it, when there are few
                rate, seconds = 4 * self.hertz(c), clocks / 12e6
                edges = int(rate * seconds)
                exact = edges < 1000 and rate > 0.0
                taken = edges / rate if exact and edges else seconds
                counts.append(edges + 1)
                times.append(min(int(taken * 48e6 + 0.5), 0xffffffff))
                longest = max(longest, taken)
            return longest, a(struct.pack('<6I3B', *counts, *times, 0, 0, 0))
        if major == 0x08:
            where, size = data[1], data[2]
            return 0.0, a(bytes((where, size)) + bytes(self.internal[where:where + min(size, 60)]))
        if major == 0x12:
            where, size = struct.unpack_from('>H', data, 1)[0], data[3]
            return 0.0, a(data[1:4] + bytes(self.external[where:where + min(size, 59)]))
        if major == 0x21:
            return 0.0, a()
        if major == 0x94:
            return 0.0, bytes((0, 1 if getattr(self.screen, 'ambient', False) else 0)) + bytes(62)
        if major == 0x99:
            self.tries += 1
            return 0.0, a(bytes(self.random.randrange(256) for _ in range(62)))
        if major == 0x9a:
            self.answers.append(data)
            if self.tries == self.key:
                self.locked = False
            return 0.0, a(b'\0' if self.locked else b'\x77')
        return 0.0, a(status=0x80)

    def period(self, edges, mask, a):
        """how long each channel took for so many edges; it gives up after 6 seconds"""
        clocks, longest = [], 0.0
        for c in range(3):
            taken = 0
            if mask >> c & 1 and edges[c]:
                seconds = edges[c] / (2 * self.hertz(c)) if self.hertz(c) > 0.0 else 99.0
                longest = max(longest, min(seconds, 6.0))
                taken = int(seconds * 12e6 + 0.5) if seconds < 6.0 else 0
            clocks.append(taken)
        if self.revision[:1] != b'A' and not any(clocks):
            return longest, a(status=0x83)
        return longest, a(struct.pack('<3I', *clocks))

    @staticmethod
    def answer(status, major, payload=b''):
        return (bytes((status, major)) + payload).ljust(64, b'\0')[:64]


class Spyder(Meter):
    """what the SpyderX, the SpyderX2 and the Spyder of 2024 have in common"""
    vendor = 0x085c
    serial = b'12345678'
    channels = 3
    seconds = 0.714

    def config(self):
        return config([(0, (255, 0, 0, b'', ((0x81, 2, 64, 0), (0x01, 2, 64, 0))))])

    def device(self):
        return device(self.vendor, self.product, 255)

    def control(self, kind, request, value, index, length, data):
        if kind == 0x41 and request == 0x02 and value == 2:
            return b''
        return super().control(kind, request, value, index, length, data)

    def out(self, data):
        if len(data) < 5:
            return None
        command, nonce, size = struct.unpack_from('>BHH', data)
        if size != len(data) - 5:
            return 0.0, struct.pack('>3H', nonce, 1, 0)[:5]
        seconds, error, body = self.ask(command, data[5:])
        return seconds, struct.pack('>HBH', nonce, error, len(body)) + body

    @staticmethod
    def checked(body):
        return body + bytes((sum(body) & 0xff,))

    def counts(self, sensor, gain):
        return max(0, min(65535, int(gain * self.seen(sensor) + 0.5)))


def fitted(sensors, primaries):
    """the matrix of the maker: what makes the XYZ of these three lights of what the sensors see of them"""
    see = [[physics.through(s, p) for p in primaries] for s in sensors]
    right = [[physics.xyz(p)[i] for p in primaries] for i in range(3)]
    return physics.matrix(right, physics.inverse(see))


class SpyderX(Spyder):
    product = 0x0a00
    kinds = 4
    dark, more = (7, 9, 8, 6), (3, 5, 2, 0)  # what it says that it reads of nothing, and what it reads beyond that

    def ask(self, command, data):
        if command == 0xd9 and not data:
            return 0.0, 0, b'1.00' + bytes(0x17 - 4)
        if command == 0xc2 and not data:
            return 0.0, 0, (bytes(9) + self.serial).ljust(0x25, b'\0')
        if command == 0xcb and len(data) == 1:
            if data[0] >= self.kinds:
                return 0.0, 1, b''
            m = fitted(physics.SENSORS, physics.DISPLAYS['oled'])
            flat = [m[i][j] / self.gain for i in range(3) for j in range(3)]
            return 0.0, 0, self.checked(struct.pack('>BBH', data[0], 3, 714) + struct.pack('<9f', *flat) + b'\0')
        if command == 0xc3 and len(data) == 1:
            if data[0] != 3:
                return 0.0, 1, b''
            return 0.0, 0, self.checked(bytes((3, 200, 201, 202, 203)) + bytes(self.dark))
        if command == 0xd2 and len(data) == 7:
            raw = [min(65535, self.counts(s, self.gain) + d + m) for s, d, m in zip(physics.SENSORS, self.dark, self.more)]
            return self.seconds, 0, struct.pack('>4H', *raw, 0)
        if command == 0xd4 and len(data) == 2:
            return 0.1, 0, ambient(self.screen, data)
        return 0.0, 1, b''

    gain = 15.0


def ambient(screen, data):
    """its other sensor (AMS TSL25721): all of the light, and the infrared, for a room of so many lux"""
    lux = getattr(screen, 'room', 0.0)
    gain = {0x00: 1.0, 0x01: 8.0, 0x10: 16.0, 0x11: 120.0}.get(data[1], 1.0)
    counts = lux * data[0] * gain / (44.0 * 60.0)
    infrared = 0.1 * counts / (1.0 - 1.87 * 0.1)
    return struct.pack('>2H', min(65535, int(infrared * 10 + 0.5)), min(65535, int(infrared + 0.5))) + data


class SpyderX2(Spyder):
    product = 0x0a0a
    kinds = 5
    gain = 15.0
    dark = (7, 9, 8, 6, 7, 5)
    more = (2, 1, 3, 1, 2, 1)
    high = 0  # the kinds that it can measure by itself: a mask of 16 bits

    # six of them: each of the three filters of above in two halves
    def sensors(self):
        halves = []
        for s in physics.SENSORS:
            top = max(range(len(s)), key=lambda i: s[i])
            halves.append([v if i <= top else 0.0 for i, v in enumerate(s)])
            halves.append([v if i > top else 0.0 for i, v in enumerate(s)])
        return halves

    def ask(self, command, data):
        if command == 0xc2 and not data:
            body = bytearray(0x25)
            body[0:4] = b'2.00'
            body[4:12] = self.serial
            if self.high:
                body[17:20] = b'\x09\x08\x01'
                struct.pack_into('>H', body, 20, self.high)
                body[35] = self.kinds
            return 0.0, 0, bytes(body)
        if command == 0xf6 and len(data) == 1:
            if data[0] >= self.kinds:
                return 0.0, 1, b''
            m = fitted(physics.SENSORS, physics.DISPLAYS['oled'])
            # XYZ = k * (m * counts) + o: the matrix is given for half of it, so that a gain that is not used shows
            flat = [0.5 * m[i][j // 2] / self.gain for j in range(6) for i in range(3)]
            body = struct.pack('>BBH6B', data[0], 2, 714, 0, 1, 2, 3, 4, 5) + struct.pack('<18f', *flat)
            body += struct.pack('<6f', 2.0, 0.0, 2.0, 0.0, 2.0, 0.0) + b'\0'
            return 0.0, 0, self.checked(body)
        if command == 0xf7 and len(data) == 1:
            if data[0] != 2:
                return 0.0, 1, b''
            return 0.0, 0, self.checked(struct.pack('>HB', 714, 2) + bytes((0, 1, 2, 3, 4, 5)) + bytes((128,) * 6) + bytes(self.dark))
        if command == 0xf2 and len(data) == 15:
            raw = [min(65535, self.counts(s, self.gain) + d + m) for s, d, m in zip(self.sensors(), self.dark, self.more)]
            return self.seconds, 0, struct.pack('>6H', *raw)
        if command == 0xfa and len(data) == 1 and self.high >> data[0] & 1:
            m = fitted(physics.SENSORS, physics.DISPLAYS['oled'])
            see = [self.seen(s) for s in physics.SENSORS]
            value = [sum(m[i][j] * see[j] for j in range(3)) for i in range(3)]
            return self.seconds, 0, data + struct.pack('<3f', *value)
        if command == 0xd4 and len(data) == 2:
            return 0.1, 0, ambient(self.screen, data)
        return 0.0, 1, b''


class Spyder2024(SpyderX2):
    product = 0x0a0b
    kinds = 7
    high = 0b0011111


class Spyder5(Meter):
    """seven sensors, each of which gives a frequency; what each of them sees, in its memory"""
    vendor, product = 0x085c, 0x0500
    version, bits = 10, 1
    where, order = 0x12c, '<'  # of its memory: the sensors
    places = (1, 0, 5, 2, 7, 6, 4)  # what each of them has among the eight numbers of an answer
    SCALE = 1000
    SIZE = 1024

    def __init__(self, screen, seed=1):
        super().__init__(screen, seed)
        # Hz for each mW/m2/sr/nm, times nm, over 8.125; and what it is at 380, 390... 780 nm is what it knows of them
        self.sensors = [physics.mix((40.0, s)) for s in physics.SEVEN]
        self.bent = 0.0  # how far from a straight line it is, and says that it is: of Y at 100 cd/m2
        self.asked, self.wrong = [], []
        self.memory = self.made()

    def config(self):
        return config([(0, (255, 0, 0, b'', ((0x81, 3, 8, 10),)))])

    def device(self):
        return device(self.vendor, self.product, 255)

    def made(self):
        out = bytearray(1024)
        out[5], out[6] = self.version, self.bits
        out[8:16] = b'87654321'
        struct.pack_into('>H', out, 21, self.SCALE)
        struct.pack_into('>27f', out, 60, *self.straight())
        for j, sensor in enumerate(self.sensors):
            struct.pack_into(self.order + '41H', out, self.where + 82 * j, *(int(sensor[10 * i] * self.SCALE + 0.5) for i in range(41)))
        return self.sign(out)

    def straight(self):
        """its second matrix: of X, Y, Z, their products and their squares"""
        rows = [[1.0 if i == k else 0.0 for k in range(9)] for i in range(3)]
        for i in range(3):
            rows[i][6 + i] = self.bent / 100.0  # (of its own square)
        return [v for row in rows for v in row]

    @staticmethod
    def sign(memory):
        struct.pack_into('>I', memory, 1020, zlib.crc32(bytes(memory[:1020])))
        return memory

    def hertz(self, j):
        return 8.125 * self.seen(self.sensors[j])

    def reading(self, clocks):
        """of each sensor, the clock of its last edge and of its first one, and how many there were"""
        three = [[0] * 8 for _ in range(3)]
        for j, place in enumerate(self.places):
            rate = self.hertz(j)
            first = self.random.random() / rate if rate > 0.0 else 1e9
            edges = int((clocks / 1e6 - first) * rate) + 1 if first < clocks / 1e6 else 0
            if edges:
                values = int((first + (edges - 1) / rate) * 1e6), int(first * 1e6), edges
                for row, value in zip(three, values):
                    row[place] = min(value, 0xffffff)
        return b''.join(struct.pack('<I', v)[:3] for row in three for v in row)

    def control(self, kind, request, value, index, length, data):
        if kind not in (0x40, 0xc0):
            return super().control(kind, request, value, index, length, data)
        self.asked.append(request)
        clocks = (value & 0xff) << 16 | value & 0xff00 | index & 0xff
        if kind == 0xc0 and request == 0xc4:
            return bytes(self.memory[value:value + index]) if index == length and value + index <= self.SIZE else None
        if kind == 0x40 and request in (0xc1, 0xc2) and self.later:
            self.wrong.append('asked again before it had answered')
        if kind == 0x40 and request == 0xc2 and not length:
            rate = self.hertz(1)
            period = min(65534, int(1e6 / rate)) if rate * clocks / 1e6 > 2.0 else -1  # (0, 0: there is not enough light)
            self.later = [(clocks / 1e6, struct.pack('>2H', max(period, 0), period + 1) + bytes(4))]
            return b''
        if kind == 0x40 and request == 0xc1 and length == 8:
            all_of_it = bytes(8) + self.reading(clocks)
            self.later = [(clocks / 1e6 if at == 0 else 0.0, all_of_it[at:at + 8]) for at in range(0, 80, 8)]
            return b''
        if kind == 0x40 and request == 0xf6 and not length:
            return b''
        self.wrong.append('%02x %02x' % (kind, request))
        return None


class Spyder4(Spyder5):
    product = 0x0400
    version, bits = 7, 6
    where, order = 0xaa, '>'
    places = (0, 1, 2, 5, 6, 7, 4)


def nearest(sensors, lights, weights, least=1e-4):
    """the matrix of a maker for more sensors than lights: the one that is wrong by the least, with the smallest numbers"""
    see = [[w * physics.through(s, light) for s in sensors] for light, w in zip(lights, weights)]
    right = [[w * v for v in physics.xyz(light)] for light, w in zip(lights, weights)]
    n, scale = len(sensors), max(v for row in see for v in row) ** 2
    rows = [[sum(a[i] * a[j] for a in see) + (least * scale if i == j else 0.0) for j in range(n)] +
            [sum(a[i] * b[k] for a, b in zip(see, right)) for k in range(3)] for i in range(n)]
    for i in range(n):  # (what is on its diagonal is never nothing: least)
        rows[i] = [v / rows[i][i] for v in rows[i]]
        for j in range(n):
            if j != i:
                rows[j] = [v - rows[j][i] * w for v, w in zip(rows[j], rows[i])]
    return [[rows[j][n + k] for j in range(n)] for k in range(3)]


class Spyder3(Spyder4):
    """the same sensors, and of what each of them sees its memory says nothing: it has a matrix, for the displays that there
    were, and no sum"""
    product = 0x0300
    version, bits = 4, 15
    SIZE = 512

    def made(self):
        out = bytearray(self.SIZE)
        out[5], out[6] = self.version, self.bits
        out[8:16] = b'87654321'
        lights = [physics.scaled(p, 100.0) for kind in ('lcd', 'lcd-wide') for p in physics.DISPLAYS[kind]]
        matrix = nearest(self.sensors, lights, (1.0, 1.0, 1.0, 0.1, 0.1, 0.1), 1e-7)
        for i, row in enumerate(matrix):
            struct.pack_into('>9f', out, 256 + 36 * i, 0.0, 0.0, *row)
            struct.pack_into('>9f', out, 16 + 36 * i, 0.0, 0.0, *(v / 16.0 for v in row))  # (one that nobody uses)
        struct.pack_into('>27f', out, 384, *self.straight())
        struct.pack_into('>27f', out, 128, *self.straight())
        return out

    @staticmethod
    def sign(memory):
        return memory


class ColorHug2(Meter):
    """as its firmware 2.0.7 says"""
    vendor, product = 0x273f, 0x1004
    first = False
    firmware = (2, 0, 7)
    # CH_ERROR_...
    UNKNOWN_CMD, INVALID_VALUE, NO_CALIBRATION, OVERFLOW_SENSOR = 0x01, 0x0a, 0x0c, 0x0f
    # CalibrationMap: which of the 64 matrices is for an LCD, a CRT, a projector and an LED one (0: the factory's alone)
    map = (0, 1, 2, 0, 0, 0)
    matrices = (0,)  # the ones that somebody wrote to it

    def config(self):
        out = [(0xff, ord('F'), ord('W'), b'', ()), (0xff, ord('G'), ord('U'), b'', ())][:1 if self.first else 2]
        out = [(i + 1, o) for i, o in enumerate(out)]
        body = config(out + [(0, (3, 0, 0, HID, ((0x81, 3, 64, 1), (0x01, 3, 64, 1))))])
        # (the first one says that it has one interface, and has two)
        return body[:4] + b'\x01' + body[5:] if self.first else body

    def __init__(self, screen, seed=1):
        super().__init__(screen, seed)
        # 3 filters and what each cd/m2 is: its numbers are of 16.16 bits
        self.matrix = fitted(physics.SENSORS, physics.DISPLAYS['oled'])
        self.multiplier = 0 if self.first else 3
        self.integral = 0
        self.leds = []

    def out(self, data):
        command = data[0] if data else 0
        a = lambda payload=b'', error=0: bytes((error, command)) + payload + b'\xff' * (62 - len(payload))
        fixed = lambda v: struct.pack('<i', max(-2 ** 31, min(2 ** 31 - 1, int(math.floor(v * 65536.0 + 0.5)))))
        if command == 0x07:
            return 0.0, a(struct.pack('<3H', *self.firmware))
        if command == 0x0b:
            return 0.0, a(struct.pack('<I', 1234))
        if command == 0x0e:
            self.leds.append(data[1])
            return 0.0, a()
        if self.first and command == 0x04:
            self.multiplier = data[1]
            return 0.0, a()
        if self.first and command == 0x06:
            self.integral, = struct.unpack_from('<H', data, 1)
            return 0.0, a()
        if self.first and command == 0x2a:
            return 0.0, a(fixed(1.0))
        if command == 0x24 and not self.first:
            return 0.0, a(struct.pack('<h', 25 * 256))
        if command in (0x22, 0x23):
            see = [self.seen(s) if self.multiplier else 0.0 for s in physics.SENSORS]
            if max(see) > 0x7fff / 8:
                return 0.5, a(error=self.OVERFLOW_SENSOR)
            if command == 0x23:
                which, = struct.unpack_from('<H', data, 1)
                if which > 64 + 6:
                    return 0.0, a(error=self.INVALID_VALUE)
                if which >= 64:
                    which = (self.map + (0,))[which - 64]
                if which not in self.matrices:
                    return 0.5, a(error=self.NO_CALIBRATION)
                see = [sum(self.matrix[i][j] * see[j] for j in range(3)) for i in range(3)]
            return 0.5, a(b''.join(fixed(v) for v in see))
        return 0.0, a(error=self.UNKNOWN_CMD)


class ColorHug(ColorHug2):
    product = 0x1001
    first = True
    firmware = (1, 2, 5)


class Faulty:
    """A meter to which something happens at the n-th thing that it is asked, or from there on.

    what: silent, stall, gone, late, short, long, error, echo, garbage, nan, big, flip (some bits of each answer)
    """

    def __init__(self, meter, what, at=0, seed=1, once=False, only=None):
        self.meter, self.what, self.at, self.once, self.only = meter, what, at, once, only
        self.random = random.Random(seed)
        self.count = 0

    def __getattr__(self, name):
        return getattr(self.meter, name)

    @property
    def busy(self):
        return self.meter.busy

    @busy.setter
    def busy(self, times):
        self.meter.busy = times

    @property
    def later(self):
        return self.meter.later

    @later.setter
    def later(self, what):
        self.meter.later = what

    def control(self, kind, request, value, index, length, data):
        """(of those that are asked by control requests: what is read by one is its answer, and else what is left for later)"""
        mine = kind in (0x40, 0xc0) and isinstance(self.meter, Spyder5) and (self.only is None or request in self.only)
        self.count += mine
        now = mine and self.count > self.at and not (self.once and self.count > self.at + 1)
        if now and self.what in ('gone', 'stall'):
            return 'gone' if self.what == 'gone' else None
        answer = self.meter.control(kind, request, value, index, length, data)
        if not now:
            return answer
        if self.what in ('silent', 'late'):
            self.meter.later = [(s + 100.0, b) for s, b in self.meter.later] if self.what == 'late' else []
            return answer if kind == 0x40 else 'silent'
        if kind == 0xc0:
            return self.changed(answer) if answer else answer
        if self.meter.later:
            at = self.random.randrange(len(self.meter.later))
            seconds, body = self.meter.later[at]
            self.meter.later[at] = seconds, self.changed(body)
        return answer

    def changed(self, body):
        r = self.random
        if self.what == 'short':
            return body[:r.randrange(len(body))]
        if self.what == 'long':
            return body + bytes(r.randrange(1, 200))
        if self.what == 'flip':
            out = bytearray(body)
            for _ in range(r.randrange(1, 6)):
                out[r.randrange(len(out))] ^= 1 << r.randrange(8)
            return bytes(out)
        return bytes(r.randrange(256) for _ in range(len(body)))

    def out(self, data):
        if self.only is None or (data and data[0] in self.only):
            self.count += 1
        now = self.count > self.at and (self.only is None or (data and data[0] in self.only))
        if now and self.once and self.count > self.at + 1:
            now = False
        if now and self.what == 'silent':
            return None
        if now and self.what in ('gone', 'stall'):
            return self.what
        answer = self.meter.out(data)
        if not now or not isinstance(answer, tuple):
            return answer
        seconds, body = answer
        r = self.random
        if self.what == 'late':
            return seconds + 100.0, body
        if self.what == 'short':
            return seconds, body[:r.randrange(len(body))]
        if self.what == 'long':
            return seconds, body + bytes(r.randrange(1, 200))
        if self.what == 'error':
            return seconds, bytes((0x55,)) + body[1:] if len(body) == 64 else body[:2] + b'\x55' + body[3:]
        if self.what == 'echo':
            return seconds, body[:1] + bytes((body[1] ^ 0x3c,)) + body[2:]
        if self.what == 'garbage':
            return seconds, bytes(r.randrange(256) for _ in range(len(body)))
        if self.what in ('nan', 'big'):
            value = struct.pack('<f', float('nan') if self.what == 'nan' else 3e38)
            head = 6 if len(body) == 18 else 5  # (18: what a Spyder of 2024 measures by itself, after which it was)
            return seconds, body[:head] + value * ((len(body) - head) // 4) + bytes((len(body) - head) % 4)
        if self.what == 'flip':
            out = bytearray(body)
            for _ in range(r.randrange(1, 6)):
                if out:
                    out[r.randrange(len(out))] ^= 1 << r.randrange(8)
            if r.random() < 0.3 and len(out) >= 6 and isinstance(self.meter, Spyder):
                out[-1] = sum(out[5:-1]) & 0xff  # one whose sum is right gets further
            return seconds, bytes(out)
        raise ValueError(self.what)


METERS = {
    'i1d3': I1d3,
    'i1d3-b': lambda screen, seed=1: I1d3(screen, seed, aio=True),
    'i1d3-oem': lambda screen, seed=1: I1d3(screen, seed, aio=True, key=5),
    'colormunki': lambda screen, seed=1: I1d3(screen, seed, kind=2),
    'spyder3': Spyder3,
    'spyder4': Spyder4,
    'spyder5': Spyder5,
    'spyderx': SpyderX,
    'spyderx2': SpyderX2,
    'spyder2024': Spyder2024,
    'colorhug': ColorHug,
    'colorhug2': ColorHug2,
}
