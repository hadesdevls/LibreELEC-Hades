#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
"""Dolby TrueHD streams with a 16-channel presentation (the objects of Dolby Atmos), made here.

What public sources say of it: the access units and the restart headers are those that FFmpeg reads; the matrices
that change along an access unit are those of US 9,826,327 B2 (f(t) = (t - t1) / T, T an access unit, and the
delta goes into its matrix after it); the metadata is the one of ETSI TS 103 420, clause 5, in the container of ETSI
TS 102 366, H.2. The samples are coded as plain numbers: the codes and filters are the same in every
presentation, and the real stream of FATE has them.

  truehd_objects.py <mlpdec.c of FFmpeg> <folder>: the streams of truehd_objects.c, and what has to come out"""
import array
import os
import random
import sys

UNIT = 40


class Bits:
    def __init__(self):
        self.parts = []
        self.size = 0

    def put(self, size, value):
        if size:
            self.parts.append(format(value & (1 << size) - 1, "0%db" % size))
            self.size += size

    def add(self, other):
        self.parts += other.parts
        self.size += other.size

    def pad(self, multiple):
        self.put(-self.size % multiple, 0)

    def bytes(self):
        assert self.size % 8 == 0
        return int("".join(self.parts) or "0", 2).to_bytes(self.size // 8, "big")


def table(poly, bits):
    out = []
    for value in range(256):
        value <<= bits - 8
        for _ in range(8):
            value = value << 1 ^ (poly if value >> bits - 1 else 0)
            value &= (1 << bits) - 1
        out.append(value)
    return out


TABLE_2D, TABLE_63, TABLE_1D = table(0x2D, 16), table(0x63, 8), table(0x1D, 8)


def parity(data):
    value = 0
    for byte in data:
        value ^= byte
    return value


def major_sync_crc(data):
    value = 0
    for byte in data[:-2]:
        value = (value << 8 & 0xFFFF) ^ TABLE_2D[value >> 8 ^ byte]
    return value ^ int.from_bytes(data[-2:], "big")


def substream_crc(data):
    value = 0x3C
    for byte in data[:-1]:
        value = TABLE_63[value ^ byte]
    return value ^ data[-1]


def restart_crc(bits):
    """Of the bits of a restart header, which starts two bits after the start of a byte."""
    line = "00" + "".join(bits.parts)
    whole = len(line) // 8
    value = 0
    for n in range(whole):
        value = TABLE_1D[value] ^ int(line[8 * n:8 * n + 8], 2)
    for bit in line[8 * whole:]:
        value <<= 1
        if value & 0x100:
            value ^= 0x11D
        value ^= int(bit)
    return value


# ---- the metadata

def oamd(places, lfe=1, offset=0, updates=((0, 1536),), total=None):
    """object_audio_metadata_payload() of a program of objects only, and an LFE or none. places[update][object]: x
    and y 0 to 62, z -15 to 15, gain in dB or None for silence, size 0 to 31."""
    objects = len(places[0])
    b = Bits()
    b.put(2, 0)
    b.put(5, (total or objects + lfe) - 1)
    b.put(1, 1)  # b_dyn_object_only_program
    b.put(1, lfe)
    b.put(1, 0)
    b.put(4, 1)  # one element
    e = Bits()
    e.put(1, 0)
    e.put(2, 2 if offset else 0)
    e.put(5 if offset else 0, offset)
    e.put(3, len(updates) - 1)
    for start, ramp in updates:
        e.put(6, start)
        if ramp in (0, 512, 1536):
            e.put(2, (0, 512, 1536).index(ramp))
        else:
            e.put(3, 6)
            e.put(11, ramp)
    e.put(1, 1)
    for o in range(objects + lfe):
        for u in range(len(updates)):
            x, y, z, gain, size = (0, 0, 0, 0, 0) if o < lfe else places[u][o - lfe]
            e.put(1, 0)  # b_object_not_active
            e.put(2 if u else 0, 1)
            e.put(2, 1 if gain is None else 0 if gain == 0 else 2)
            if gain:
                e.put(6, 15 - gain if gain > 0 else 14 - gain)
            e.put(1, 1)  # b_default_object_priority
            if o < lfe:
                e.put(2 if u else 0, 0)
            else:
                if u:
                    e.put(2, 1)
                    e.put(1, 0)  # b_differential_position_specified
                e.put(6, x)
                e.put(6, y)
                e.put(1, z >= 0)
                e.put(4, abs(z))
                e.put(1, 0)  # b_object_distance_specified
                e.put(3, 0)  # zones
                e.put(1, 1)  # b_enable_elevation
                e.put(2, 1)
                e.put(5, size)
                e.put(1, 0)  # b_object_use_screen_ref
                e.put(1, 0)  # b_object_snap
            e.put(1, 0)
    e.pad(8)
    b.put(4, 1)
    size = e.size // 8 - 1  # variable_bits_max(4, 4)
    groups = [size & 15]
    while size > 15:
        size = (size >> 4) - 1
        groups.insert(0, size & 15)
    for n, group in enumerate(groups):
        b.put(4, group)
        b.put(1, n + 1 < len(groups))
    b.add(e)
    b.pad(8)
    return b.bytes()


def emdf(payload, kind=11):
    """emdf_container() without its sync word, and its length before it: what follows the substreams."""
    b = Bits()
    b.put(5, 0)
    b.put(5, kind)
    b.put(3, 0)
    b.put(1, 1)  # codecdatae
    b.put(8, 0)
    b.put(1, 0)
    b.put(1, 1)  # payload_frame_aligned
    b.put(2, 0)
    b.put(7, 0)
    if len(payload) > 255:
        b.put(8, (len(payload) >> 8) - 1)
        b.put(1, 1)
    b.put(8, len(payload))
    b.put(1, 0)
    for byte in payload:
        b.put(8, byte)
    b.put(5, 0)
    b.put(4, 4)
    b.put(8, 0)
    b.pad(8)
    return b.bytes()


def extra_data(container, parity_off=0, nibble_off=0, length_off=0):
    data = (len(container) + length_off).to_bytes(2, "big") + container
    data += b"\0" * (1 - len(data) % 2)
    words = (len(data) + 1) // 2
    nibble = 0xF ^ words & 15 ^ words >> 4 & 15 ^ words >> 8 ^ nibble_off
    return (nibble << 12 | words).to_bytes(2, "big") + data + bytes([parity(data) ^ 0xA9 ^ parity_off])


# ---- the sound

class Matrix:
    """One matrix: whole numbers of frac + 2 bits (their sign among them), and what they change in each access
    unit, in numbers of delta_bits whose unit is 2^precision times smaller."""
    def __init__(self, out, seed, frac=14, shift=0, lsbs=0, noise=0, delta=None, delta_bits=1, precision=0):
        self.out, self.seed, self.frac, self.shift, self.lsbs, self.noise = out, seed, frac, shift, lsbs, noise
        self.delta, self.delta_bits, self.precision = delta or [0] * len(seed), delta_bits, precision


class Stream:
    """unit(bed, own, ...) makes an access unit. bed: 40 samples of the 8 channels of the mix, in 24 bits; own: those
    that the fourth substream adds, or all when it is the whole presentation (extended 0)."""
    def __init__(self, channels=12, extended=3, restart=16, crcs=True, lfe=1, flag=1, info=0xFC, noise_table=None,
                 seed=1):
        self.channels, self.extended, self.restart, self.crcs, self.info = channels, extended, restart, crcs, info
        self.low = 8 if extended else 0
        self.lfe, self.flag, self.noise_table = lfe, flag, noise_table
        self.random = random.Random(seed)
        self.assign = list(range(channels))  # assign[matrix channel]: the output channel
        self.shift = [0] * channels
        self.quant = [0] * channels
        self.noise_shift = 0
        self.matrices = []
        self.units = 0
        self.check = self.bed_check = self.check_off = 0
        self.out = []  # of the last unit: [sample][channel]
        self.end = None

    def major_sync(self):
        b = Bits()
        for size, value in ((32, 0xF8726FBA), (32, 0x0067804F), (16, 0xB752), (16, self.flag << 12), (16, 0),
                            (16, 0x87D0), (4, 4), (2, 0), (2, self.extended), (8, self.info), (63, 0), (1, 1),
                            (4, 1), (5, 31), (6, 35), (5, self.channels - 1), (1, 1), (1, self.lfe)):
            b.put(size, value)
        b.put(26 * 8 + 32 - b.size, 0)
        data = b.bytes()
        return data + major_sync_crc(data).to_bytes(2, "big")

    def restart_header(self, sync, low, high, last, check, assign, noise=(0, 0)):
        b = Bits()
        for size, value in ((14, sync), (16, self.units * UNIT), (4, low), (4, high), (4, last), (4, noise[0]),
                            (23, noise[1]), (4, 15), (5, 24), (5, 24), (5, 24), (1, 0),
                            (8, check ^ check >> 8 ^ check >> 16 ^ check >> 24), (16, 0)):
            b.put(size, value)
        for channel in assign:
            b.put(6, channel)
        b.put(8, restart_crc(b))
        return b

    def substream(self, head, rows):
        """head: the bits before the samples; rows: one string of bits per sample."""
        b = head
        b.parts += rows
        b.size += sum(map(len, rows))
        b.put(1, 1)
        b.pad(16)
        if self.end is not None:
            b.put(16, 0xD234)
            b.put(16, 0x2000 | self.end)
        data = b.bytes()
        if self.crcs:
            data += bytes([parity(data) ^ 0xA9, substream_crc(data)])
        return data

    def noise(self):
        out = []
        for _ in range(64):
            top = self.seed >> 15 & 0xFF
            out.append(self.noise_table[top])
            self.seed = (self.seed << 8 ^ top ^ top << 5) & 0xFFFFFFFF
        return out

    def decode(self, bed, own, lsbs):
        """What a decoder has to give: each matrix in turn, the whole part of its growth first."""
        known = {0: 0, 1: 6, 2: 2, 3: 0}[self.extended]  # the channels before are of substreams that are not in it
        out = [[0] * min(known, self.low) + list(row[known:self.low]) + list(more) for row, more in zip(bed, own)]
        noise = self.noise()
        for n, m in enumerate(self.matrices):
            one = 18 + m.shift - m.frac  # 2.18 fixed point
            index, step = len(self.matrices) - n, 2 * (len(self.matrices) - n) + 1
            for t, x in enumerate(out):
                start = sum(c * v for c, v in zip(m.now, x))
                grow = sum(c * (1 << one - m.precision) * v for c, v in zip(m.delta, x)) >> 18
                start += grow * (t * (65536 // UNIT)) * 4
                if m.noise:
                    start += noise[index & 63] << m.noise + 11
                    index = (index & 63) + step
                x[m.out] = (start >> 18 & -1 << self.quant[m.out]) + lsbs[t][n]
            m.now = [c + d * (1 << one - m.precision) for c, d in zip(m.now, m.delta)]
        return out

    def unit(self, bed, own, matrices=None, seeds=False, deltas=None, extra=b"", samples=UNIT):
        """matrices: new ones; seeds: only new numbers for them; deltas: 0 none any more, 1 new ones, 2 new ones and
        the size of them."""
        start = self.units % self.restart == 0
        self.end = None if samples == UNIT else UNIT - samples
        begin = Bits()
        begin.put(1, start)
        begin.put(1 if start else 0, 1)
        parts = []
        for low, high, last, sync in ((0, 1, 1, 0x31EA), (2, 5, 5, 0x31EA), (6, 7, 7, 0x31EB)):
            head = Bits()
            head.add(begin)
            if start:
                head.add(self.restart_header(sync, low, high, last, self.bed_check if last == 7 else 0, range(last + 1)))
                head.put(1, 0)
                head.put(1, 1)
                head.put(9, UNIT)
                head.put(3 + high - low + 1, 0)
            parts.append(self.substream(head, [format(v + (1 << 23), "024b") for row in bed for v in row[low:high + 1]]))
        if start:
            self.bed_check = 0
        for row in bed[:samples]:
            for channel, v in enumerate(row):
                self.bed_check ^= (v & 0xFFFFFF) << channel

        head = Bits()
        change = matrices is not None or seeds or deltas is not None
        if start:
            self.seed = self.random.getrandbits(23)
            head.add(begin)
            head.add(self.restart_header(0x31EC, self.low, self.channels - 1, self.channels - 1,
                                         self.check ^ self.check_off, self.assign, (0, self.seed)))
            self.check = 0
            self.matrices = []
        else:
            head.put(1, change)
            head.put(1 if change else 0, 0)
        if matrices is not None:
            self.matrices = matrices
        if start or change:
            head.put(1, 0)
            head.put(1, start)
            head.put(9 if start else 0, UNIT)
            head.put(1, change)
            if change:
                self.matrix_params(head, matrices is not None, matrices is not None or seeds, deltas)
            head.put(1, start)
            for shift in self.shift if start else ():
                head.put(4, shift)
            head.put(1, start)
            for quant in self.quant if start else ():
                head.put(4, quant)
            for _ in range(self.low, self.channels):
                head.put(1, start)
                head.put(5 if start else 0, 0)  # no filters, no offset, no codebook
                head.put(5 if start else 0, 24)
        lsbs = [[self.random.getrandbits(m.lsbs) if m.lsbs else 0 for m in self.matrices] for _ in range(UNIT)]
        rows = []
        for more, few in zip(own, lsbs):
            row = "".join(format(v, "0%db" % m.lsbs) for v, m in zip(few, self.matrices) if m.lsbs)
            for channel, v in enumerate(more, self.low):
                quant = self.quant[channel]
                assert v & (1 << quant) - 1 == 0
                row += format((v + (1 << 23)) >> quant, "0%db" % (24 - quant))
            rows.append(row)
        parts.append(self.substream(head, rows))

        decoded = self.decode(bed, own, lsbs)
        self.out = []
        for x in decoded[:samples]:
            row = [0] * self.channels
            for channel, v in enumerate(x):
                v <<= self.shift[channel]
                self.check ^= (v & 0xFFFFFF) << (channel & 7)
                row[self.assign[channel]] = v
            self.out.append(row)

        sync = self.major_sync() if start else b""
        directory = Bits()
        end = 0
        for data in parts:
            end += len(data)
            directory.put(4, (0 if start else 4) | (2 if self.crcs else 0))
            directory.put(12, end // 2)
        directory = directory.bytes()
        size = 4 + len(sync) + len(directory) + end + len(extra)
        assert size % 2 == 0 and size < 8192
        head = (size // 2).to_bytes(2, "big") + (self.units * UNIT & 0xFFFF).to_bytes(2, "big")
        nibble = parity(head + directory)
        nibble = (nibble >> 4 ^ nibble) & 15 ^ 15
        self.units += 1
        return bytes([head[0] | nibble << 4]) + head[1:] + sync + directory + b"".join(parts) + extra

    def matrix_params(self, b, new, seeds, deltas):
        b.put(1, seeds)
        if seeds:
            b.put(1, new)
            if new:
                b.put(4, len(self.matrices) - 1)
                for m in self.matrices:
                    m.mask = sum(1 << channel for channel, c in enumerate(m.seed) if c)
                    for size, value in ((4, m.out), (4, m.frac), (3, m.shift + 1), (2, m.lsbs), (4, m.noise)):
                        b.put(size, value)
                    b.put(self.channels, m.mask)
            for m in self.matrices:
                for channel, c in enumerate(m.seed):
                    if m.mask >> channel & 1:
                        assert -1 << m.frac + 1 <= c < 1 << m.frac + 1
                        b.put(m.frac + 2, c)
                    else:
                        assert c == 0
                m.now = [c * (1 << 18 + m.shift - m.frac) for c in m.seed]
        if deltas is None and not new:
            b.put(2, 2)  # as they are
            return
        b.put(1, bool(deltas))
        if not deltas:
            for m in self.matrices:
                m.delta = [0] * len(m.seed)
            return
        b.put(1, 1)
        b.put(1, deltas == 2)
        if deltas == 2:
            for m in self.matrices:
                b.put(4, m.delta_bits - 1)
                b.put(2, m.precision)
        for m in self.matrices:
            for channel, c in enumerate(m.delta):
                if m.delta_bits > 1 and m.mask >> channel & 1:
                    assert -1 << m.delta_bits - 1 <= c < 1 << m.delta_bits - 1
                    b.put(m.delta_bits, c)
                else:
                    assert c == 0


# ---- the streams of the test

class File:
    """A stream, and what each of its units has to give: channels, samples, times checked, size of the metadata;
    the samples of each channel; the metadata."""
    def __init__(self, folder, name):
        self.path = os.path.join(folder, name)
        self.stream, self.wanted, self.sizes = [], [], []

    def add(self, stream, data, checked, metadata=b"", given=True):
        self.stream.append(data)
        self.sizes.append(len(data))
        rows = stream.out if given else []
        values = array.array("i", [stream.channels if given else 0, len(stream.out), checked if given else 0,
                                   len(metadata)])
        if rows:
            values.extend(row[channel] * 256 for channel in range(stream.channels) for row in rows)
        self.wanted.append(values.tobytes() + metadata)

    def write(self):
        with open(self.path + ".thd", "wb") as f:
            f.write(b"".join(self.stream))
        with open(self.path + ".out", "wb") as f:
            f.write(b"".join(self.wanted))
        print(os.path.basename(self.path), len(self.sizes), "units")


def sound(rng, channels, bits, quant=()):
    return [[rng.randrange(-1 << bits, 1 << bits) & (-1 << (quant[c] if quant else 0)) for c in range(channels)]
            for _ in range(UNIT)]


def any_matrices(rng, stream, known, moving):
    """Each one leaves the sound of the same order: what goes past 24 bits is an error, and has its own test."""
    matrices = []
    for out in rng.sample(range(stream.channels), rng.randint(1, stream.channels)):
        frac, shift = rng.randint(6, 14), rng.choice((-1, 0, 0, 1, 2))
        room = (1 << frac) >> max(shift, 0)
        seed = [rng.randrange(-room, room) // 8 if rng.random() < 0.8 else 0 for _ in range(stream.channels)]
        seed[out] = room // 2 or 1
        m = Matrix(out, seed, frac, shift, rng.randint(0, 3), rng.choice((0, 0, 1, 2, 3)))
        if moving:
            any_deltas(rng, m)
        matrices.append(m)
    return matrices


def any_deltas(rng, m, size=True):
    if size:
        m.delta_bits, m.precision = rng.randint(1, 8), rng.randint(0, 3)
    top = 1 << m.delta_bits - 1
    m.delta = [rng.randrange(-top, top) >> max(0, 5 - m.precision - (14 - m.frac)) if c and m.delta_bits > 1 else 0
               for c in m.seed]


def moving(folder, table, name, channels, extended, units, seed, crcs=True, wrong=None, loud=None, shift=0, flag=1,
           info=0xFC):
    """wrong: the restart header whose check is not the one of what was before it; loud: the unit whose sound goes
    past 24 bits, after which there is none until it starts anew."""
    rng = random.Random(seed)
    stream = Stream(channels, extended, noise_table=table, seed=seed, crcs=crcs, flag=flag, info=info)
    rng.shuffle(stream.assign)
    stream.shift = [shift] * channels
    stream.quant = [rng.choice((0, 0, 1, 4)) for _ in range(channels)]
    f = File(folder, name)
    checked = 0
    given = info >> 7 == 1
    for n in range(units):
        if n % 16 == 0 and loud is not None and n > loud:
            given, loud, checked = True, None, 0
        elif n % 16 == 0 and n:
            checked = -1 if wrong == n else max(checked, 0) + 1
            stream.check_off = 1 if wrong == n else 0
        bed = sound(rng, 8, 17)
        mine = sound(rng, channels - stream.low, 17, stream.quant[stream.low:])
        kind = 0 if n % 16 == 0 else rng.randint(1, 8)
        args = {}
        if kind == 0:
            args = dict(matrices=any_matrices(rng, stream, 0, True), deltas=2)
        elif kind == 1:
            args = dict(matrices=any_matrices(rng, stream, 0, False))
        elif kind == 2:
            for m in stream.matrices:
                any_deltas(rng, m, False)
            args = dict(deltas=1)
        elif kind == 3:
            for m in stream.matrices:
                m.seed = [c - c // 4 for c in m.seed]
                any_deltas(rng, m)
            args = dict(seeds=True, deltas=2)
        elif kind == 4:
            args = dict(deltas=0)
        elif kind == 5:
            args = dict(seeds=True)
        if n == loud:
            args = dict(matrices=[Matrix(0, [1 << 14] + [0] * (channels - 1), shift=6)])
            bed[11][0] = mine[11][0] = 1 << 17
            given = False
        metadata = b""
        extra = b""
        if n % 19 == 5:
            places = [[(rng.randrange(63), rng.randrange(63), rng.randrange(-15, 16), rng.choice((0, 3, -9, None)),
                        rng.randrange(32)) for _ in range(channels - 1)]]
            metadata = emdf(oamd(places, offset=rng.randrange(32), updates=((rng.randrange(2), 1536),)))
            extra = extra_data(metadata)
        last = n == units - 1
        data = stream.unit(bed, mine, extra=extra, samples=23 if last else UNIT, **args)
        f.add(stream, data, checked, metadata if given and flag else b"", given)
    f.write()


def main():
    with open(sys.argv[1], encoding="utf-8") as f:
        text = f.read()
    text = text[text.index("noise_table[256] = {"):]
    table = [int(n) for n in text[text.index("{") + 1:text.index("}")].split(",") if n.strip()]
    folder = sys.argv[2]
    moving(folder, table, "all", 12, 3, 130, 1)
    moving(folder, table, "two", 16, 2, 70, 2, shift=2)
    moving(folder, table, "one", 14, 1, 70, 3)
    moving(folder, table, "own", 16, 0, 70, 4, crcs=False)
    moving(folder, table, "wrong", 10, 3, 130, 5, wrong=48)
    moving(folder, table, "loud", 11, 3, 70, 6, loud=21)
    moving(folder, table, "noplaces", 12, 3, 20, 7, flag=0)
    moving(folder, table, "noobjects", 12, 3, 20, 8, info=0x7C)


if __name__ == "__main__":
    main()
