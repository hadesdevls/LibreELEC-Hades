#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# LibreELEC Hades, TEST ONLY: brighter than mastered in standard Dolby Vision output (dvbridge_render_set_brighter(),
# videoscreen.hadesdvbrighter, a choice that is not the most faithful), checked on the transports that the fidelity
# bench wrote for the same picture without it and with it (stage brighter of run-dvbridge-render.sh). The level 1
# block sent and the pixels are each checked against the curve of the scene, written here again from its definition
# and made from the metadata of the transport without it, so that the two agree with each other both ways: a picture
# taken up whose level 1 block is not, or a level 1 block taken up whose picture is not, fails.
#
# A transport file is 3840x2160 RGBA8 as GL reads it back (rows bottom first); each pixel holds the 12-bit codes of
# HDMI YCbCr 4:2:2: luma y = G << 4 | B & 15, chroma c = R << 4 | B >> 4 (ETSI GS CCM 001 V1.1.1 clause 6.4). The
# metadata are read as a display reads them: packet k from the first 1024 pixels of the k-th 3072, the bit of a pixel
# c & 1 ^ parity(c bits 11..1) ^ parity(y) (clause 6.4.2), each packet's CRC-32 (MPEG-2) whole, until a packet of
# type 0 or 3.
#
# The curve, from the transport without it (SMPTE ST 2094-10:2021 for the levels, the display's peak P and the mode
# given here):
#   - S, the scene's brightest: its level 1 maximum, with the offsets of a level 3 block added (6.1.6 to 6.1.9; level 1
#     alone where the sums do not keep 0 <= min < avg < max <= 1), the average within the minimum and the maximum;
#   - T = S + s (P - S) in cd/m2 (SMPTE ST 2084), s the smoothstep of S from 100 to 400 cd/m2, at most P and at most
#     the maximum of the display the scene was mastered on (source_max_PQ of the header, bytes 66 and 67);
#   - the knee K: halfway between the average (10 cd/m2 at least, S at most) and S in codes (mode 1, highlights), or
#     10 cd/m2 (mode 2, highlights and mid-tones);
#   - a scene at most 100 cd/m2 or from P - 0.01 cd/m2 on, at that maximum or less than 2 codes below it, or whose T
#     is less than 2 codes above S or S less than 2 above K, is not taken up: the test needs a picture that is, and fails on one that is not.
#   - the codes x of the curve: x up to K, T from S on (the code itself above T), and between them
#     x + round(floor(16 u (T - S) / d) u / (16 d)), d = S - K, u = x - K: within 0.5625 code of x + (T - S) (u/d)^2
#     (checked for every code).
# The transport with it, for every pixel and every block:
#   - its metadata are read (every CRC whole) and their header bytes are those without it;
#   - its blocks are those without it in their order, but levels 2, 8 and 10 (left out), level 1 (min, max, avg) as
#     (F(min), T, F(avg)) of the scene's values with its level 3 folded in, and level 3 with no offsets (2048 three
#     times);
#   - every luma is F(y0) on the curve as codes of its transport: a code c of 12-bit PQ is black + round(scale c / 4095),
#     with black 256 and scale 3504 (ITU-R BT.2100 narrow range at 12 bits, how the converted transport and the
#     direct way encode it) or, for the source transport (what the fidelity bench says of the picture, info.txt), the
#     code of black of the header's YCCtoRGB offset (round(4096 offset / 2^28)) and 4096 over its YCCtoRGB coefficient
#     of luma (coef / 8192): how a display reads that transport;
#   - chroma bits 11..1 are those without it; bit 0 too beyond the packets of either transport;
#   - some luma is raised; and, with --order, over all the files, some luma among the pixels whose metadata bits a
#     display reads changes its parity (else the order of the curve and the metadata bit is not tested: the bars at
#     the top of a picture stay black, a GUI drawn over them is raised by the mid-tones).
# Prints a line a file and "PASSED: 0 failed" or "FAILED: <n> failed".
# Usage: brighter_check.py [--order] <peak (12-bit PQ)> <mode 1|2> <without> <with> [<without> <with> ...]
import math
import re
import sys

import numpy as np

W, H = 3840, 2160


def nits(v):
    m1, m2 = 2610.0 / 16384.0, 2523.0 / 4096.0 * 128.0
    c1, c2, c3 = 3424.0 / 4096.0, 2413.0 / 4096.0 * 32.0, 2392.0 / 4096.0 * 32.0
    p = v ** (1.0 / m2)
    return 10000.0 * (max(p - c1, 0.0) / (c2 - c3 * p)) ** (1.0 / m1)


def code(n):
    m1, m2 = 2610.0 / 16384.0, 2523.0 / 4096.0 * 128.0
    c1, c2, c3 = 3424.0 / 4096.0, 2413.0 / 4096.0 * 32.0, 2392.0 / 4096.0 * 32.0
    y = (min(max(n, 0.0), 10000.0) / 10000.0) ** m1
    return int(math.floor(4095.0 * ((c1 + c2 * y) / (1.0 + c3 * y)) ** m2 + 0.5))


def scene(l1, l3, peak, mode, src):
    """(K, S, T) of a scene, or a reason why it is not taken up"""
    mn, mx, av = l1
    if l3 is not None:
        a = mn / 4095.0 + (l3[0] - 2048) / 2048.0
        b = mx / 4095.0 + (l3[1] - 2048) / 2048.0
        v = av / 4095.0 + (l3[2] - 2048) / 2048.0
        if 0.0 <= a < v < b <= 1.0:
            mn, mx, av = (int(math.floor(4095.0 * x + 0.5)) for x in (a, b, v))
    av = min(max(av, mn), mx)
    s, p = nits(mx / 4095.0), nits(peak / 4095.0)
    if s >= p - 0.01:
        return 'its brightest, %.0f cd/m2, is at the peak or above it' % s
    if s <= 100.0:
        return 'its brightest, %.0f cd/m2, is at most 100 cd/m2' % s
    w = min((s - 100.0) / 300.0, 1.0)
    w = w * w * (3.0 - 2.0 * w)
    t = min(code(s + w * (p - s)), peak)
    if t > src:
        t = src
        if t < mx + 2:
            return 'its brightest is at the maximum of the display it was mastered on (%d) or above it' % src
    ten = code(10.0)
    a = min(max(av, ten), mx)
    k = ten if mode == 2 else a + (mx - a) // 2
    if t < mx + 2 or mx < k + 2:
        return 'its curve moves its codes by less than 2'
    return (k, mx, t), (mn, mx, av)


def curve(x, k, s, t):
    x = np.asarray(x, np.int64)
    if t <= s or s <= k:
        return x.copy()
    d = s - k
    u = np.clip(x - k, 0, d)
    q = (16 * u * (t - s)) // d
    mid = x + (q * u + 8 * d) // (16 * d)
    return np.where(x <= k, x, np.where(x >= s, np.maximum(x, t), mid))


def code_of(c, black, scale):
    return black + int(scale * c / 4095.0 + 0.5)


def parity(v):
    v = v ^ (v >> 8)
    v = v ^ (v >> 4)
    v = v ^ (v >> 2)
    v = v ^ (v >> 1)
    return v & 1


def crc(data):
    c = 0xFFFFFFFF
    for b in data:
        c ^= b << 24
        for _ in range(8):
            c = ((c << 1) ^ 0x04C11DB7 if c & 0x80000000 else c << 1) & 0xFFFFFFFF
    return c


def tunnel(path):
    a = np.fromfile(path, np.uint8)
    if a.size != W * H * 4:
        raise ValueError('%s: %d bytes, not %d' % (path, a.size, W * H * 4))
    a = a.reshape(H, W, 4).astype(np.int64)[::-1].reshape(-1, 4)  # GL rows: bottom first; raster order
    return (a[:, 1] << 4) | (a[:, 2] & 15), (a[:, 0] << 4) | (a[:, 2] >> 4)


def metadata(y, c):
    """the payload of a transport, its packet count and whether every packet is there three times (the second and
    third 1024 pixels of its 3072 the same bits), or None and why"""
    packets, thrice = [], True
    bits = (c[:16 * 3072] & 1) ^ parity((c[:16 * 3072] >> 1) & 0x7FF) ^ parity(y[:16 * 3072])
    for k in range(16):
        at = k * 3072
        p = np.packbits(bits[at:at + 1024].astype(np.uint8)).tobytes()
        if crc(p):
            return None, 'the CRC of packet %d is not whole' % k
        thrice &= bool((bits[at:at + 1024] == bits[at + 1024:at + 2048]).all() and
                       (bits[at:at + 1024] == bits[at + 2048:at + 3072]).all())
        packets.append(p)
        if p[0] >> 6 in (0, 3):
            break
    size = packets[0][3] << 8 | packets[0][4]
    payload = bytearray()
    for i, p in enumerate(packets):
        payload += p[3 if i else 5:][:121 if i else 119]
    if len(payload) < size or size < 71:
        return None, 'a payload of %d bytes in %d packets' % (size, len(packets))
    return (bytes(payload[:size]), len(packets), thrice), None


def blocks(payload):
    out, pos = [], 71
    for _ in range(payload[70]):
        length = int.from_bytes(payload[pos:pos + 4], 'big')
        out.append((payload[pos + 4], payload[pos + 5:pos + 5 + length]))
        pos += 5 + length
    return out


def u16(b, j):
    return b[j] << 8 | b[j + 1]


def info_source(path):
    """whether the bench drew the file in the source transport (its info.txt)"""
    m = re.match(r'(.*)-(direct|composed)\.rgba$', path)
    text = open(m.group(1) + '-info.txt', encoding='utf-8').read()
    if m.group(2) == 'composed':
        return re.search(r'source transport (\d)', text).group(1) == '1'
    return re.search(r'direct \d \(source (\d)\)', text).group(1) == '1'


def main():
    args = sys.argv[1:]
    order = bool(args) and args[0] == '--order'
    args = args[1:] if order else args
    if len(args) < 4 or len(args) % 2 or args[1] not in ('1', '2'):
        print('usage: brighter_check.py [--order] <peak> <1|2> <without> <with> [...]')
        return 2
    peak, mode = int(args[0]), int(args[1])
    files = args[2:]
    failed = 0
    ordered = 0

    def fail(text):
        nonlocal failed
        failed += 1
        print('FAIL: ' + text)

    for k in range(0, len(files), 2):
        name = files[k + 1].rsplit('/', 1)[-1]
        y0, c0 = tunnel(files[k])
        y1, c1 = tunnel(files[k + 1])
        m0, why0 = metadata(y0, c0)
        m1, why1 = metadata(y1, c1)
        if not m0:
            fail('%s: the metadata without it cannot be read: %s' % (name, why0))
            continue
        if not m1:
            fail('%s: the metadata with it cannot be read: %s (the bits are not those of its luma)' % (name, why1))
            continue
        (p0, n0, thrice0), (p1, n1, thrice1) = m0, m1
        if thrice0 and not thrice1:
            fail('%s: a packet is not there three times as without it (a copy with other bits)' % name)
        b0, b1 = blocks(p0), blocks(p1)
        l1 = [b for lv, b in b0 if lv == 1]
        l3 = [b for lv, b in b0 if lv == 3]
        if len(l1) != 1 or len(l1[0]) != 6:
            fail('%s: no level 1 block without it' % name)
            continue
        l3v = (u16(l3[0], 0), u16(l3[0], 2), u16(l3[0], 4)) if l3 and len(l3[0]) == 6 else None
        got = scene((u16(l1[0], 0), u16(l1[0], 2), u16(l1[0], 4)), l3v, peak, mode, u16(p0, 66))
        if isinstance(got, str):
            fail('%s: the scene is not taken up (%s): nothing is tested' % (name, got))
            continue
        (K, S, T), (mn, mx, av) = got
        # the curve itself, for every code of 12 bits
        xs = np.arange(4096, dtype=np.int64)
        f = curve(xs, K, S, T)
        u = np.clip(xs - K, 0, S - K) / (S - K)
        ideal = np.where(xs <= K, xs, np.where(xs >= S, np.maximum(xs, T), xs + (T - S) * u * u))
        off = float(np.abs(f - ideal).max())
        if (f < xs).any() or (np.diff(f) < 0).any() or off >= 0.5625:
            fail('%s: the curve %d %d %d lowers a code, decreases or is %.3f code off' % (name, K, S, T, off))
        # the metadata with it
        want = []
        for lv, b in b0:
            if lv in (2, 8, 10):
                continue
            if lv == 1:
                v = (int(f[mn]), T, int(f[av]))
                b = bytes([v[0] >> 8, v[0] & 255, v[1] >> 8, v[1] & 255, v[2] >> 8, v[2] & 255])
            elif lv == 3:
                b = bytes([8, 0, 8, 0, 8, 0])
            want.append((lv, bytes(b)))
        left = sum(1 for lv, _ in b0 if lv in (2, 8, 10))
        if p1[:70] != p0[:70]:
            fail('%s: the header of the metadata is not the one without it' % name)
        if [(lv, bytes(b)) for lv, b in b1] != want:
            fail('%s: the blocks sent are %s, not %s' %
                 (name, ' '.join('L%d:%s' % (lv, bytes(b).hex()) for lv, b in b1),
                  ' '.join('L%d:%s' % (lv, b.hex()) for lv, b in want)))
        # the pixels
        src = info_source(files[k + 1])
        if src != info_source(files[k]):
            fail('%s: drawn in another transport than without it' % name)
        if src:
            coef = u16(p0, 2)
            coef = coef - 65536 if coef >= 32768 else coef
            offset = int.from_bytes(p0[20:24], 'big')
            black, scale = max((offset * 4096 + (1 << 27)) >> 28, 0), 4096.0 / (coef / 8192.0)
        else:
            black, scale = 256, 3504.0
        kt, st, tt = (code_of(x, black, scale) for x in (K, S, T))
        y = curve(y0, kt, st, tt)
        bad_y = int((y1 != y).sum())
        bad_c = int(((c1 >> 1) != (c0 >> 1)).sum())
        beyond = max(n0, n1) * 3072
        bad_lsb = int(((c1[beyond:] & 1) != (c0[beyond:] & 1)).sum())
        raised = y1 != y0
        # the pixels whose bits the display reads (the first copy of each packet; all three where there are three)
        carried = np.zeros(n1 * 3072, bool)
        for j in range(n1):
            carried[j * 3072:(j + 1) * 3072 if thrice0 else j * 3072 + 1024] = True
        meta = int(((parity(y1[:n1 * 3072]) != parity(y0[:n1 * 3072])) & carried).sum())
        print('%s: %s transport (black %d, PQ 1 at %d), the scene %d %d %d (%.0f, %.0f and %.0f cd/m2) as '
              'codes %d %d %d; level 1 %d %d %d sent as %s, %d blocks of trims left out, %d packets (%d without; '
              'each %s); %d lumas raised, %d off the curve, chroma bits 11..1 changed %d, bit 0 beyond the packets '
              'changed %d, metadata pixels whose luma changed its parity %d' %
              (name, 'source' if src else 'BT.2100 narrow', black, code_of(4095, black, scale), K, S, T,
               nits(K / 4095.0), nits(S / 4095.0), nits(T / 4095.0), kt, st, tt, mn, mx, av,
               ' '.join(str(u16(b, j)) for lv, b in b1 if lv == 1 for j in (0, 2, 4)) or '(none)', left, n1, n0,
               'three times' if thrice1 else 'once', int(raised.sum()), bad_y, bad_c, bad_lsb, meta))
        if not raised.any():
            fail('%s: no luma raised' % name)
        if bad_y:
            fail('%s: %d lumas off the curve' % (name, bad_y))
        if bad_c:
            fail('%s: %d chromas changed in bits 11..1' % (name, bad_c))
        if bad_lsb:
            fail('%s: %d chroma bits 0 changed beyond the metadata' % (name, bad_lsb))
        ordered += meta > 0
    print('order: %d of %d transports have a pixel of the metadata whose luma changes its parity' %
          (ordered, len(files) // 2))
    if order and not ordered:
        fail('no transport with a pixel of the metadata whose luma changes its parity: the order of the curve and the '
             'metadata bit is not tested')
    print('PASSED: 0 failed' if not failed else 'FAILED: %d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
