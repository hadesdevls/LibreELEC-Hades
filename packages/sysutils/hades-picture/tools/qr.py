# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
'''The code of squares of an address (a QR code, ISO/IEC 18004), for the screens before the interface: bytes, error
correction M (15 % of it may be hidden), versions 1 to 10, with the mask that the rules of the standard choose.

encode(b'https://...') gives its rows, lists of True (dark) and False. Nothing here is needed by the image: make-kit.py
writes the rows into it.'''

# (version: error correction bytes of each block, then the data bytes of each block: table 9, level M)
BLOCKS = {
    1: (10, [16]), 2: (16, [28]), 3: (26, [44]), 4: (18, [32] * 2), 5: (24, [43] * 2), 6: (16, [27] * 4),
    7: (18, [31] * 4), 8: (22, [38] * 2 + [39] * 2), 9: (22, [36] * 3 + [37] * 2), 10: (26, [43] * 4 + [44]),
}
# (the middles of the alignment patterns: annex E)
ALIGN = {1: [], 2: [6, 18], 3: [6, 22], 4: [6, 26], 5: [6, 30], 6: [6, 34], 7: [6, 22, 38], 8: [6, 24, 42],
         9: [6, 26, 46], 10: [6, 28, 50]}
MASKS = (
    lambda r, c: (r + c) % 2 == 0,
    lambda r, c: r % 2 == 0,
    lambda r, c: c % 3 == 0,
    lambda r, c: (r + c) % 3 == 0,
    lambda r, c: (r // 2 + c // 3) % 2 == 0,
    lambda r, c: r * c % 2 + r * c % 3 == 0,
    lambda r, c: (r * c % 2 + r * c % 3) % 2 == 0,
    lambda r, c: ((r + c) % 2 + r * c % 3) % 2 == 0,
)

EXP, LOG = [0] * 512, [0] * 256
_x = 1
for _i in range(255):
    EXP[_i], LOG[_x] = _x, _i
    _x <<= 1
    if _x & 256:
        _x ^= 0x11d
for _i in range(255, 512):
    EXP[_i] = EXP[_i - 255]


def mul(a, b):
    return EXP[LOG[a] + LOG[b]] if a and b else 0


def correction(data, n):
    '''The n error correction bytes of a block (Reed-Solomon over GF(256)).'''
    gen = [1]
    for i in range(n):
        gen = [mul(a, 1) ^ mul(b, EXP[i]) for a, b in zip(gen + [0], [0] + gen)]
    rest = list(data) + [0] * n
    for i in range(len(data)):
        lead = rest[i]
        for j, g in enumerate(gen):
            rest[i + j] ^= mul(g, lead)
    return rest[len(data):]


def codewords(data, version):
    '''The bytes that are drawn: the data with its mode and its length, filled up, and its error correction, block by
    block interleaved.'''
    ec, blocks = BLOCKS[version]
    total = sum(blocks)
    bits = '0100' + format(len(data), '08b' if version < 10 else '016b') + ''.join(format(b, '08b') for b in data)
    if len(bits) > total * 8:
        return None
    bits += '0' * min(4, total * 8 - len(bits))
    bits += '0' * (-len(bits) % 8)
    whole = [int(bits[i:i + 8], 2) for i in range(0, len(bits), 8)]
    whole += [(0xec, 0x11)[i % 2] for i in range(total - len(whole))]
    parts, at = [], 0
    for n in blocks:
        parts.append(whole[at:at + n])
        at += n
    ecs = [correction(p, ec) for p in parts]
    out = [p[i] for i in range(max(blocks)) for p in parts if i < len(p)]
    return out + [e[i] for i in range(ec) for e in ecs]


def bch(value, poly, n):
    '''value with the n bits of its check after it.'''
    rest = value << n
    while rest.bit_length() > n:
        rest ^= poly << (rest.bit_length() - n - 1)
    return value << n | rest


def frame(version):
    '''The patterns that do not depend on the data, as rows of True, False and None (free).'''
    size = 17 + 4 * version
    m = [[None] * size for _ in range(size)]

    def finder(r0, c0):
        for r in range(-1, 8):
            for c in range(-1, 8):
                if 0 <= r0 + r < size and 0 <= c0 + c < size:
                    ring = max(abs(r - 3), abs(c - 3))
                    m[r0 + r][c0 + c] = ring != 2 and ring != 4

    finder(0, 0)
    finder(0, size - 7)
    finder(size - 7, 0)
    for r in ALIGN[version]:
        for c in ALIGN[version]:
            if (r, c) not in ((6, 6), (6, size - 7), (size - 7, 6)):
                for i in range(-2, 3):
                    for j in range(-2, 3):
                        m[r + i][c + j] = max(abs(i), abs(j)) != 1
    for i in range(8, size - 8):
        m[6][i] = m[i][6] = i % 2 == 0
    # (room for the format, and for the version from 7 on)
    for i in range(9):
        for r, c in ((8, i), (i, 8)):
            if m[r][c] is None:
                m[r][c] = False
    for i in range(8):
        m[8][size - 1 - i] = m[size - 1 - i][8] = False
    m[size - 8][8] = True
    if version >= 7:
        v = bch(version, 0x1f25, 12)
        for i in range(18):
            bit = bool(v >> i & 1)
            m[i // 3][size - 11 + i % 3] = m[size - 11 + i % 3][i // 3] = bit
    return m


def write_format(m, mask):
    size = len(m)
    f = bch(mask, 0x537, 10) ^ 0x5412    # (level M is 00)
    a = [(8, 0), (8, 1), (8, 2), (8, 3), (8, 4), (8, 5), (8, 7), (8, 8), (7, 8), (5, 8), (4, 8), (3, 8), (2, 8), (1, 8),
         (0, 8)]
    b = [(size - 1 - i, 8) for i in range(7)] + [(8, size - 8 + i) for i in range(8)]
    for i in range(15):
        bit = bool(f >> (14 - i) & 1)
        for r, c in (a[i], b[i]):
            m[r][c] = bit


def path(size):
    '''The squares in the order in which the bits go into them: two columns at a time from the right, up and down.'''
    up = True
    for right in range(size - 1, 0, -2):
        if right <= 6:
            right -= 1
        for i in range(size):
            r = size - 1 - i if up else i
            yield r, right
            yield r, right - 1
        up = not up


def penalty(m):
    '''How hard a code is to read, as the standard counts it (table 11): the mask with the least is taken.'''
    size = len(m)
    score = 0
    for lines in (m, [list(x) for x in zip(*m)]):
        for line in lines:
            run = 1
            for a, b in zip(line, line[1:] + [None]):
                if a == b:
                    run += 1
                    continue
                score += run - 2 if run >= 5 else 0
                run = 1
            s = ''.join('1' if x else '0' for x in line)
            for want in ('10111010000', '00001011101'):
                at = s.find(want)
                while at >= 0:
                    score += 40
                    at = s.find(want, at + 1)
    for r in range(size - 1):
        for c in range(size - 1):
            score += 3 * (m[r][c] == m[r][c + 1] == m[r + 1][c] == m[r + 1][c + 1])
    dark = sum(map(sum, m)) * 100 / size / size
    return score + 10 * int(abs(dark - 50) / 5)


def encode(data):
    for version in BLOCKS:
        words = codewords(data, version)
        if words:
            break
    else:
        raise ValueError(f'{len(data)} bytes are too many for this code')
    base = frame(version)
    size = len(base)
    bits = ''.join(format(w, '08b') for w in words)
    best = None
    for n, mask in enumerate(MASKS):
        m = [row[:] for row in base]
        write_format(m, n)
        at = 0
        for r, c in path(size):
            if base[r][c] is None:
                m[r][c] = (at < len(bits) and bits[at] == '1') != mask(r, c)
                at += 1
        score = penalty(m)
        if best is None or score < best[0]:
            best = (score, m)
    return best[1]
