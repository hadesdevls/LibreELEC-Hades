#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# pipcodec.py: streams for the discs of pipdisc.py that no encoder of the host makes: H.264 (macroblocks of plain
# samples, and skipped ones between the pictures that begin a sequence), VC-1 advanced profile (each 8x8 block of one
# level), and the mixing metadata of E-AC-3. They are true streams, that any decoder shows as they are drawn.
import struct


class Bits:
    def __init__(self):
        self.value, self.count, self.out = 0, 0, bytearray()

    def put(self, value, n):
        self.value = self.value << n | value & (1 << n) - 1
        self.count += n
        while self.count >= 8:
            self.count -= 8
            self.out.append(self.value >> self.count & 0xFF)
        self.value &= (1 << self.count) - 1

    def ue(self, v):
        self.put(v + 1, 2 * (v + 1).bit_length() - 1)

    def se(self, v):
        self.ue(2 * v - 1 if v > 0 else -2 * v)

    def align(self, bit=0):
        while self.count:
            self.put(bit, 1)

    def end(self):
        """the stop bit and zeros"""
        self.put(1, 1)
        self.align()
        return bytes(self.out)


def escaped(payload):
    """emulation prevention: 00 00 0x with x <= 3 -> 00 00 03 0x"""
    out, at = bytearray(), 0
    while True:
        i = payload.find(b'\0\0', at)
        if i < 0 or i + 2 >= len(payload):
            return bytes(out + payload[at:])
        if payload[i + 2] <= 3:
            out += payload[at:i + 2] + b'\3'
            at = i + 2
        else:
            out += payload[at:i + 1]
            at = i + 1


def h264(pictures, width, height, every, rate):
    """access units of 4:2:0 pictures (a numpy plane of each of Y, U, V), a sequence each <every>"""
    mw, mh = width // 16, height // 16
    sps = Bits()
    for v, n in ((77, 8), (0x40, 8), (40, 8)):  # Main, level 4
        sps.put(v, n)
    sps.ue(0)
    sps.ue(0)                    # frame_num of 4 bits
    sps.ue(2)                    # shown in the order of the stream
    sps.ue(1)
    sps.put(0, 1)
    sps.ue(mw - 1)
    sps.ue(mh - 1)
    sps.put(0b110, 3)            # frames only, direct 8x8, no crop
    sps.put(1, 1)                # vui
    sps.put(0, 1)
    sps.put(0, 1)
    sps.put(0b101, 3)            # video_signal_type_present, format 1 (PAL...) comes next
    sps.put(0b01, 2)
    sps.put(0, 1)                # limited range
    sps.put(1, 1)
    for v in (6, 6, 6):          # BT.601, 525 lines
        sps.put(v, 8)
    sps.put(0, 1)
    sps.put(1, 1)
    sps.put(rate[1], 32)
    sps.put(rate[0] * 2, 32)
    sps.put(1, 1)
    sps.put(0b0000, 4)
    pps = Bits()
    pps.ue(0)
    pps.ue(0)
    pps.put(0, 2)
    pps.ue(0)
    pps.ue(0)
    pps.ue(0)
    pps.put(0, 3)
    pps.se(0)
    pps.se(0)
    pps.se(0)
    pps.put(0b100, 3)            # the deblocking filter can be off
    head = b'\0\0\0\1\x67' + escaped(sps.end()) + b'\0\0\0\1\x68' + escaped(pps.end())
    before = None
    for n, (y, u, v) in enumerate(pictures):
        first = n % every == 0
        b = Bits()
        b.ue(0)
        b.ue(7 if first else 5)
        b.ue(0)
        b.put(n % every % 16, 4)
        if first:
            b.ue(n // every % 2)
        else:
            b.put(0, 2)          # the last picture is the reference
        b.put(0, 2) if first else b.put(0, 1)
        b.se(0)
        b.ue(1)                  # no deblocking
        skipped = 0
        for my in range(mh):
            for mx in range(mw):
                at = [(y, 16 * my, 16 * mx, 16), (u, 8 * my, 8 * mx, 8), (v, 8 * my, 8 * mx, 8)]
                raw = b''.join(p[r:r + s, c:c + s].tobytes() for p, r, c, s in at)
                if not first:
                    if raw == b''.join(p[r:r + s, c:c + s].tobytes()
                                       for p, (_, r, c, s) in zip(before, at)):
                        skipped += 1
                        continue
                    b.ue(skipped)
                    skipped = 0
                b.ue(25 if first else 30)  # I_PCM
                b.align()
                b.out += raw
        if not first and skipped:
            b.ue(skipped)
        before = (y, u, v)
        yield b'\0\0\0\1\x09\xF0' + (head if first else b'') + b'\0\0\1' + (b'\x65' if first else b'\x41') + escaped(b.end())


def vc1(pictures, width, height, rate_code):
    """frames of flat 8x8 blocks: (Y of width/8 by height/8, U and V of half of that), all of them I pictures"""
    def bdu(code, bits):
        return b'\0\0\1' + bytes([code]) + escaped(bits.end())

    s = Bits()
    for v, n in ((3, 2), (3, 3), (1, 2), (0, 3), (0, 5), (0, 1), (width // 2 - 1, 12), (height // 2 - 1, 12), (0, 1), (0, 1),
                 (0, 1), (0, 1), (1, 1), (0, 1), (1, 1), (width - 1, 14), (height - 1, 14), (1, 1), (1, 4), (1, 1), (0, 1),
                 (rate_code, 8), (2, 4), (1, 1), (6, 8), (6, 8), (6, 8), (0, 1)):
        s.put(v, n)
    e = Bits()
    for v, n in ((0, 1), (1, 1), (0, 1), (0, 1), (0, 1), (0, 1), (0, 1), (0, 2), (0, 1), (0, 1), (0, 2), (0, 1), (0, 1), (0, 1)):
        e.put(v, n)
    head = bdu(0x0F, s) + bdu(0x0E, e)
    scale = 8  # of DC at PQUANT 4
    # the codes of a difference of 0 and of an escape, of luma and chroma (SMPTE 421M, tables of TRANSDCTAB 0)
    zero, escape = ((1, 1), (0, 2)), ((0x6078F, 24), (0x60888F, 23))

    def level(v):
        return round((int(v) - 128) * 64 / 9 / scale)

    for y, u, v in pictures:
        b = Bits()
        b.put(0b110, 3)          # I
        b.put(0, 1)              # RNDCTRL
        b.put(4, 5)              # PQINDEX
        b.put(0, 1)
        b.put(0, 1)              # ACPRED: raw, in each macroblock
        b.put(0, 4)
        b.put(0, 1)              # the AC tables, and the DC one
        b.put(0, 1)
        b.put(0, 1)
        planes = [[[level(x) for x in row] for row in p] for p in (y, u, v)]

        def block(plane, row, col, chroma):
            p = planes[plane]
            top, left = row > 0, col > 0
            a = p[row - 1][col] if top else 0
            c = p[row][col - 1] if left else 0
            d = p[row - 1][col - 1] if top and left else 0
            if left and (not top or abs(a - d) <= abs(d - c)):
                guess = c
            else:
                guess = a if top else 0
            diff = p[row][col] - guess
            if diff == 0:
                b.put(*zero[chroma])
            else:
                b.put(*escape[chroma])
                b.put(abs(diff), 8)
                b.put(diff < 0, 1)

        for my in range(height // 16):
            for mx in range(width // 16):
                b.put(1, 1)      # no block has AC
                b.put(0, 1)      # ACPRED
                for k in range(4):
                    block(0, 2 * my + (k >> 1), 2 * mx + (k & 1), 0)
                block(1, my, mx, 1)
                block(2, my, mx, 1)
        yield head + bdu(0x0D, b)


def crc16(data):
    """of AC-3: x^16 + x^15 + x^2 + 1"""
    crc = 0
    for v in data:
        crc ^= v << 8
        for _ in range(8):
            crc = (crc << 1 ^ 0x8005) & 0xFFFF if crc & 0x8000 else crc << 1
    return crc


def mixed(frame, film, commentary):
    """a frame of E-AC-3 2.0 of FFmpeg that says how loud the film and itself are in the mix, in dB (None: mute)"""
    bits = ''.join(format(x, '08b') for x in frame)
    # (syncword, strmtyp, substreamid, frmsiz, fscod, numblkscod, acmod, lfeon) bsid, dialnorm, compre
    if int(bits[40:45], 2) != 16:
        raise ValueError('no E-AC-3')
    at = 50 + (9 if bits[50] == '1' else 1)
    end = at + (6 if bits[at] == '1' else 1)  # mixmdate, and what FFmpeg writes after it: all of it absent
    code = [format(0 if db is None else db + 51, '06b') for db in (commentary, film)]
    new = '1' + '1' + code[0] + '1' + code[1] + '00' + '0'
    body = (bits[:at] + new + bits[end:])[:-18]
    # made up to whole words with zeros before the last 18 bits (auxdatae, crcrsv, crc2)
    words = -(-(len(body) + 18 - len(bits)) // 16)
    body = body.ljust(len(bits) + 16 * words - 18, '0') + '00'
    body = body[:21] + format(len(frame) // 2 + words - 1, '011b') + body[32:]
    out = int(body, 2).to_bytes(len(body) // 8, 'big')
    return out + struct.pack('>H', crc16(out[2:]))


def frames(eac3):
    at = 0
    while at + 6 <= len(eac3):
        size = 2 * ((struct.unpack('>H', eac3[at + 2:at + 4])[0] & 0x7FF) + 1)
        yield eac3[at:at + size]
        at += size


def transport(units, pid, kind, step, base=900000):
    """a transport stream of one program with one video: <units> at every <step> (1/90000 s) from <base>"""
    def crc32(data):
        crc = 0xFFFFFFFF
        for v in data:
            crc ^= v << 24
            for _ in range(8):
                crc = (crc << 1 ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 else crc << 1
        return struct.pack('>I', crc)

    def section(table, number, body):
        s = bytes([table]) + struct.pack('>HH', 0xB000 | 5 + len(body) + 4, number) + b'\xC1\0\0' + body
        return b'\0' + s + crc32(s)

    counters = {}

    def packets(on, data, begins, pcr=None):
        out = bytearray()
        while data:
            n = counters[on] = (counters.get(on, -1) + 1) % 16
            field = b''
            if pcr is not None:
                field = b'\x10' + struct.pack('>IH', pcr >> 1, (pcr & 1) << 15 | 0x7E00)
            room = 184 - (len(field) + 1 if field else 0)
            if len(data) < room:
                if not field:
                    field = b'\0'
                    room = 182
                if len(data) < room:
                    field += b'\xFF' * (room - len(data))
                    room = len(data)
                elif not data[room:]:
                    pass
            part, data = data[:room], data[room:]
            head = bytes([0x47, (0x40 if begins else 0) | on >> 8, on & 0xFF, (0x30 if field else 0x10) | n])
            packet = head + (bytes([len(field)]) + field if field else b'') + part
            if len(packet) != 188:
                raise ValueError(len(packet))
            out += packet
            begins, pcr = False, None
        return bytes(out)

    pat = section(0, 1, struct.pack('>HH', 1, 0xE100)).ljust(184, b'\xFF')
    pmt = section(2, 1, struct.pack('>HH', 0xE000 | pid, 0xF000) + bytes([kind]) + struct.pack('>HH', 0xE000 | pid, 0xF000))
    for n, unit in enumerate(units):
        t = base + round(n * step)
        if n % 12 == 0:
            yield packets(0, pat, True) + packets(0x100, pmt.ljust(184, b'\xFF'), True)
        stamp = bytes([0x21 | t >> 29 & 0xE, t >> 22 & 0xFF, t >> 14 & 0xFE | 1, t >> 7 & 0xFF, t << 1 & 0xFE | 1])
        yield packets(pid, b'\0\0\1\xE0\0\0\x84\x80\x05' + stamp + unit, True, t - 45000)
