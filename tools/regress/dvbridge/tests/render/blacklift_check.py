#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# LibreELEC Hades, TEST ONLY: the black lifted in the pixels of standard Dolby Vision output
# (dvbridge_render_set_black_lift(), videoscreen.hadesdvblacklift, issue #37), checked on the transports that the
# fidelity bench wrote for the same picture without it and with it (stage blacklift of run-dvbridge-render.sh).
#
# A transport file is 3840x2160 RGBA8 as GL reads it back (rows bottom first); each pixel holds the 12-bit codes of
# HDMI YCbCr 4:2:2: luma y = G << 4 | B & 15, chroma c = R << 4 | B >> 4 (ETSI GS CCM 001 V1.1.1 clause 6.4).
# For every pixel, with y0, c0 the codes without the lift and y1, c1 those with it:
#   - y1 is the curve of dvbridge_black_lift_code() (dvbridge_gl_pack.h) of y0, written here again from its
#     definition: y0 + lift below black, y0 + round((4 lift - d)^2 / (16 lift)) at d = y0 - black from 0 to 4 lift,
#     y0 from there on;
#   - chroma bits 11..1 are those of c0;
#   - the metadata bit is the same: where a pixel carries one (the first pixels of the raster, 3072 a packet, at
#     least one packet, at most 16), its descrambled value bit = c & 1 ^ parity(c bits 11..1) ^ parity(y bits 11..0)
#     (clause 6.4.2) is that of the transport without the lift; where it carries none, c & 1 is c0 & 1. Where the
#     lift changes the parity of a luma, the two cases tell apart: the pixels whose chroma bit 0 changed have to come
#     before every pixel whose descrambled bit changed, with the end of a whole packet between them. At least one
#     file has to have a luma of the first packet whose parity the lift changes (a GUI drawn over the top of the
#     picture can leave none in a file): else the order of the lift and the metadata bit is not tested.
# The curve itself is checked too, for every code of 12 bits: never lower, never decreasing, at most one code a
# step above black, the code of black raised by lift, and every code from black + 4 lift on as it is.
# Prints a line a file and "PASSED: 0 failed" or "FAILED: <n> failed".
# Usage: blacklift_check.py <lift> <black> <without> <with> [<without> <with> ...]
import sys

import numpy as np

W, H = 3840, 2160


def lift_code(y, black, lift):
    y = np.asarray(y, np.int64)
    if lift == 0:
        return y.copy()
    span = 4 * lift
    d = np.clip(y - black, 0, span)
    r = span - d
    up = (r * r + 8 * lift) // (16 * lift)
    return np.where(y < black, y + lift, y + up)


def parity(v):
    v = v ^ (v >> 8)
    v = v ^ (v >> 4)
    v = v ^ (v >> 2)
    v = v ^ (v >> 1)
    return v & 1


def tunnel(path):
    a = np.fromfile(path, np.uint8)
    if a.size != W * H * 4:
        raise ValueError('%s: %d bytes, not %d' % (path, a.size, W * H * 4))
    a = a.reshape(H, W, 4).astype(np.int64)[::-1].reshape(-1, 4)  # GL rows: bottom first; raster order
    y = (a[:, 1] << 4) | (a[:, 2] & 15)
    c = (a[:, 0] << 4) | (a[:, 2] >> 4)
    return y, c


def main():
    lift, black = int(sys.argv[1]), int(sys.argv[2])
    files = sys.argv[3:]
    if lift <= 0 or len(files) < 2 or len(files) % 2:
        print('usage: blacklift_check.py <lift > 0> <black> <without> <with> [...]')
        return 2
    failed = 0
    ordered = 0  # files whose first packet has a luma that changes its parity: they test the order

    def fail(text):
        nonlocal failed
        failed += 1
        print('FAIL: ' + text)

    # the curve, for every code
    codes = np.arange(4096, dtype=np.int64)
    out = lift_code(codes, black, lift)
    steps = np.diff(out)
    above = codes[1:] > black
    if (out < codes).any():
        fail('the curve lowers a code')
    if (steps < 0).any():
        fail('the curve decreases somewhere')
    if (steps[above] > 1).any():
        fail('a step of the curve above black is more than one code')
    if out[black] != black + lift:
        fail('black goes to %d, not %d' % (out[black], black + lift))
    if (out[black + 4 * lift:] != codes[black + 4 * lift:]).any():
        fail('a code from black + 4 lift on is changed')
    print('curve: lift %d, black %d: black to %d, the codes from %d on as they are, %d codes changed' %
          (lift, black, out[black], black + 4 * lift, int((out != codes).sum())))

    for k in range(0, len(files), 2):
        y0, c0 = tunnel(files[k])
        y1, c1 = tunnel(files[k + 1])
        name = files[k + 1].rsplit('/', 1)[-1]
        bad_y = int((y1 != lift_code(y0, black, lift)).sum())
        bad_c = int(((c1 >> 1) != (c0 >> 1)).sum())
        changed = y1 != y0
        flips = parity(y1) != parity(y0)
        d0 = (c0 & 1) ^ parity((c0 >> 1) & 0x7FF) ^ parity(y0)
        d1 = (c1 & 1) ^ parity((c1 >> 1) & 0x7FF) ^ parity(y1)
        lsb = (c1 & 1) != (c0 & 1)
        desc = d1 != d0
        # a pixel whose luma kept its parity: nothing may change in its chroma bit 0, metadata or not
        bad_kept = int((~flips & lsb).sum())
        both = int((flips & lsb & desc).sum())  # cannot be: one or the other
        meta = np.flatnonzero(flips & lsb)      # bit 0 moved with the parity: a pixel that carries a bit
        plain = np.flatnonzero(flips & desc)    # bit 0 kept: a pixel that carries none
        last_meta = int(meta[-1]) if meta.size else -1
        first_plain = int(plain[0]) if plain.size else W * H
        # the end of the metadata: a whole number of packets, at least one and at most 16, after every pixel that
        # carries a bit and not after any pixel that carries none
        ends = [p * 3072 for p in range(1, 17) if last_meta < p * 3072 <= first_plain]
        print('%s: %d pixels with the luma lifted, %d with its parity changed; luma off the curve %d, chroma bits '
              '11..1 changed %d, chroma bit 0 changed with the parity kept %d; metadata pixels by the parity: the last '
              '%d, the first without %d, the end of the packets possible at %s' %
              (name, int(changed.sum()), int(flips.sum()), bad_y, bad_c, bad_kept, last_meta, first_plain,
               ','.join(str(e) for e in ends) if ends else 'none'))
        if not changed.any():
            fail('%s: no luma lifted' % name)
        if bad_y:
            fail('%s: %d lumas off the curve' % (name, bad_y))
        if bad_c:
            fail('%s: %d chromas changed in bits 11..1' % (name, bad_c))
        if bad_kept or both:
            fail('%s: %d chroma bits 0 changed where the parity of the luma did not' % (name, bad_kept + both))
        if not ends:
            fail('%s: no end of whole packets between the pixels that carry the metadata and those that do not: the '
                 'metadata bits are not those of the transport without the lift' % name)
        if (flips[:3072]).any():
            ordered += 1
        else:
            print('%s: no luma of the first packet changes its parity (the GUI covers it): the order of the lift and '
                  'the metadata bit is not tested on this one' % name)
    if not ordered:
        fail('no transport with a luma of the first packet whose parity changes: the order of the lift and the '
             'metadata bit is not tested')
    print('PASSED: 0 failed' if not failed else 'FAILED: %d failed' % failed)
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
