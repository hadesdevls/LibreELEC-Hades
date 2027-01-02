#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# dtsx_make.py: DTS-HD Master Audio streams written by this file, with the extension of the standard presentation of
# DTS:X at the end of each frame (ffmpeg-9998-45), and what a decoder has to give for them. Each channel is a tone of
# its own, coded whole (no core, no prediction): a 7.1 bed, and in the extension four heights, each folded into the
# speaker of the bed below it at 23170/32768, as an encoder leaves it for the players that do not read the extension.
# No DTS:X of a disc is used or needed.
#
# usage: dtsx_make.py <out.dts> <want-bed.s32> <want-heights.s32> [seconds] [kind] [bits of the heights]
#   kind: x (the extension), plain (without it), badtable (its table of sizes damaged in the frames 20 to 29),
#         cut (its data ends in the middle, in the same frames), imax (the word of the other presentations)
#   want-bed: FL FR FC LFE BL BR SL SR as coded (the heights in it); want-heights: the twelve of 7.1.4, the heights out
#   of the bed, in the order of FFmpeg. Both 32 bits, little endian, interleaved
import math, struct, sys

RATE, FRAME, SEGS = 48000, 512, 2
# the speakers of DTS in the order of their bits, and the place of each in FFmpeg's 7.1.4
#           C  L  R  LFE Lsr Rsr Lss Rss
MASK = (1 << 0) | (1 << 1) | (1 << 2) | (1 << 5) | (1 << 7) | (1 << 8) | (1 << 9) | (1 << 10)
PLACE = [2, 0, 1, 3, 4, 5, 6, 7]
FOLD = {1: 0, 2: 1, 4: 2, 5: 3}  # place in the bed as coded: which height is in it


def crc16(data):
    c = 0xFFFF
    for b in data:
        c ^= b << 8
        for _ in range(8):
            c = ((c << 1) ^ 0x1021 if c & 0x8000 else c << 1) & 0xFFFF
    return c


class Bits:
    def __init__(self):
        self.p = []

    def put(self, v, n):
        assert 0 <= v < (1 << n), (v, n)
        self.p.append(format(v, '0%db' % n))

    def data(self, size=None, crc=False):
        s = ''.join(self.p)
        s += '0' * (-len(s) % 8)
        b = int(s, 2).to_bytes(len(s) // 8, 'big') if s else b''
        if size is not None:
            b += bytes(size - (2 if crc else 0) - len(b))
        return b


def protect(data, skip=0):
    return data + struct.pack('>H', crc16(data[skip:]))


def zigzag(v):
    return (v << 1) if v >= 0 else ((-v - 1) << 1) | 1


def set_header(channels, bits, mask):
    """The header of a channel set; mask None: the one of the heights, which has none"""
    size = 24
    b = Bits()
    b.put(size - 1, 10)
    b.put(channels - 1, 4)
    b.put((1 << channels) - 1, channels)  # no channel is coded against the core
    b.put(bits - 1, 5)
    b.put(24 - 1, 5)
    b.put(12, 4)  # 48000 Hz
    b.put(0, 2)
    b.put(0, 2)
    if mask is None:
        b.put(0, 1)  # no mapping coefficients
    else:
        b.put(1, 1)  # primary
        b.put(0, 1)  # no downmix coefficients
        b.put(1, 1)  # in the hierarchy
        b.put(1, 1)  # the speakers follow
        b.put(mask, 16)
    b.put(0, 1)  # no decorrelation
    for _ in range(channels):
        b.put(0, 4)  # no adaptive prediction
    for _ in range(channels):
        b.put(0, 2)  # no fixed prediction
    return protect(b.data(size, True))


def segment(samples, seg):
    """One segment of a channel set, all its channels with one linear code"""
    n = FRAME // SEGS
    part = [[zigzag(v) for v in ch[seg * n:(seg + 1) * n]] for ch in samples]
    width = max(2, max(max(ch) for ch in part).bit_length())
    b = Bits()
    if seg:
        b.put(0, 1)  # parameters of its own
    b.put(1, 1)  # one for all the channels
    b.put(0, 1)  # linear
    if not seg:
        b.put(0, 5)
    b.put(width - 1, 5)
    for ch in part:
        for v in ch:
            b.put(v, width)
    return b.data()


def navi(sizes):
    b = Bits()
    for s in sizes:
        b.put(s - 1, 20)
    return protect(b.data())


def xll_frame(bed, heights, height_bits, kind, damaged):
    body = [segment(bed, s) for s in range(SEGS)]
    data = set_header(8, 24, MASK) + navi([len(s) for s in body]) + b''.join(body)
    head_size = 24
    if heights is not None or kind == 'imax':
        data += bytes(-(head_size + len(data)) % 4)
        word = 0xF14000D0 if kind == 'imax' else 0x02000850
        data += struct.pack('>I', word) + bytes(18)  # 22 bytes in all
        if heights is not None:
            parts = [segment(heights, s) for s in range(SEGS)]
            table = navi([len(s) for s in parts])
            if damaged and kind == 'badtable':
                table = bytes([table[0], table[1] ^ 0x10]) + table[2:]
            data += set_header(4, height_bits, None) + table
            data += parts[0] if damaged and kind == 'cut' else b''.join(parts)
            data += bytes(2)  # the trailer
    data += bytes(-(head_size + len(data)) % 4)
    b = Bits()
    b.put(0x41A29547, 32)
    b.put(0, 4)
    b.put(head_size - 1, 8)
    b.put(24 - 1, 5)
    b.put(head_size + len(data) - 1, 24)
    b.put(0, 4)  # one channel set
    b.put(int(math.log2(SEGS)), 4)
    b.put(int(math.log2(FRAME // SEGS)), 4)
    b.put(20 - 1, 5)
    b.put(0, 2)
    b.put(0, 1)
    b.put(16 - 1, 5)
    return protect(b.data(head_size, True), 4) + data


def substream(xll):
    """The extension substream around one asset of lossless sound"""
    d = Bits()
    dsize = 24
    d.put(dsize - 1, 9)
    d.put(0, 3)
    d.put(0, 3)  # no type, language or text
    d.put(24 - 1, 5)
    d.put(12, 4)
    d.put(8 - 1, 8)
    d.put(1, 1)  # each channel is a speaker
    d.put(0, 1)
    d.put(0, 1)
    d.put(1, 1)
    d.put(3, 2)
    d.put(0x1 | 0x2 | 0x8 | 0x40 | 0x800, 16)  # C, LR, LFE, LsrRsr, LssRss
    d.put(0, 3)
    d.put(0, 2)  # no range control, no dialog normalization
    d.put(1, 2)  # lossless only
    d.put(len(xll) - 1, 20)
    d.put(0, 1)  # its first word is not repeated here
    d.put(1, 3)  # the number of the stream
    desc = d.data(dsize)
    hsize = 40 + 4
    b = Bits()
    b.put(0x64582025, 32)
    b.put(0, 8)
    b.put(0, 2)
    b.put(1, 1)
    b.put(hsize - 1, 12)
    b.put(hsize + len(xll) - 1, 20)
    b.put(1, 1)
    b.put(2, 2)
    b.put(0, 3)  # 512 samples
    b.put(0, 1)
    b.put(0, 3)
    b.put(0, 3)
    b.put(1, 1)
    b.put(1, 8)
    b.put(0, 1)  # no mixing
    b.put(len(xll) - 1, 20)
    for byte in desc:
        b.put(byte, 8)
    return protect(b.data(hsize, True), 5) + xll


def main():
    out, wantbed, wantx = sys.argv[1:4]
    seconds = float(sys.argv[4]) if len(sys.argv) > 4 else 1.0
    kind = sys.argv[5] if len(sys.argv) > 5 else 'x'
    bits = int(sys.argv[6]) if len(sys.argv) > 6 else 24
    frames = int(seconds * RATE / FRAME)
    #        C    L    R    LFE Lsr  Rsr  Lss  Rss
    tones = [440, 262, 330, 50, 523, 587, 659, 784]
    high = [1047, 1319, 1568, 1976]
    step = 1 << (24 - bits)
    with open(out, 'wb') as f, open(wantbed, 'wb') as fb, open(wantx, 'wb') as fx:
        for n in range(frames):
            t = range(n * FRAME, (n + 1) * FRAME)
            own = [[round(900000 * math.sin(2 * math.pi * hz * i / RATE)) for i in t] for hz in tones]
            up = [[round(700000 * math.sin(2 * math.pi * hz * i / RATE) / step) for i in t] for hz in high]
            whole = [[v * step for v in ch] for ch in up]
            bed = [list(ch) for ch in own]
            for c, h in FOLD.items():
                bed[c] = [a + ((b * 23170 + 0x4000) >> 15) for a, b in zip(own[c], whole[h])]
            damaged = 20 <= n < 30
            heights = up if kind in ('x', 'badtable', 'cut') else None
            f.write(substream(xll_frame(bed, heights, bits, kind, damaged)))
            silent = heights is not None and damaged and kind != 'x'
            for i in range(FRAME):
                row = [0] * 12
                for c in range(8):
                    row[PLACE[c]] = bed[c][i]
                fb.write(struct.pack('<8i', *[v << 8 for v in row[:8]]))
                for c in range(8):
                    row[PLACE[c]] = bed[c][i] if silent else own[c][i]
                for h in range(4):
                    row[8 + h] = 0 if silent else whole[h][i]
                fx.write(struct.pack('<12i', *[v << 8 for v in row]))


main()
