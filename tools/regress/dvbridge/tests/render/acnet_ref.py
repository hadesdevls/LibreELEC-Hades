#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# acnet_ref.py: TEST ONLY. The reference that upscale_acnet_test.c checks the drawing of ACNet f8b8 against, computed
# once and kept in ref/render/acnet-f8b8.ref. It holds the picture of the test and the luma that the shader gives it.
# The picture is a luma of 32x24 codes of 16 bits in limited range, made of integers so that it is the same wherever
# it is made: a gradient, a dark outline, a bright disc, noise and stripes one pixel wide. The luma, twice its size,
# is the passes of the shader as acnet_strict.py reads them, computed in double precision:
# - each pass a convolution of the textures that it binds, the texels outside the picture those of its edge (as
#   libplacebo samples the textures of a hook, clamped to the edge);
# - PReLU and the residual sums;
# - and the pixel shuffle, clamped to [0, 1].
# The file names the SHA256 of the shader that it was computed from. It is made again only where the shader changes,
# and is then checked as a new reference.
# Usage: acnet_ref.py <acnet_f8b8.glsl> <out .ref>
import hashlib
import importlib.util
import os
import sys

W, H = 32, 24


def strict_reader():
    path = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'acnet_strict.py')
    spec = importlib.util.spec_from_file_location('acnet_strict', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    return mod


def picture():
    """The codes of the picture (16 bits, limited range: 10-bit codes 64 to 940 times 64), row by row"""
    codes = []
    lcg = 12345
    for y in range(H):
        for x in range(W):
            lcg = (lcg * 1103515245 + 12345) % (1 << 31)
            if y >= 18:
                c = 800 if x % 2 else 200  # stripes one pixel wide
            elif abs(2 * x - 3 * y - 4) <= 1:
                c = 96  # a dark outline
            elif (x - 22) ** 2 + (y - 8) ** 2 <= 25:
                c = 900  # a bright disc
            elif x < 12:
                c = 120 + 25 * x + 11 * y  # a gradient
            else:
                c = 400 + (lcg >> 16) % 200  # noise
            codes.append(c * 64)
    return codes


def run(passes, luma):
    """The passes on the luma (floats, row by row): the luma of twice the size, row by row"""
    idx = [[min(max(yy, 0), H - 1) * W + min(max(xx, 0), W - 1) for xx in range(-1, W + 1)] for yy in range(-1, H + 1)]

    def at(x, y, ox, oy):
        return idx[y + int(oy) + 1][x + int(ox) + 1]

    tex = {}
    for p in passes[:-1]:
        out = []
        for y in range(H):
            for x in range(W):
                r = None
                for op in p['ops']:
                    k = op[0]
                    if k == 'bias':
                        r = list(op[1])
                    elif k == 'luma':
                        v = luma[at(x, y, *op[2])]
                        r = [r[c] + op[1][c] * v for c in range(4)]
                    elif k == 'mat':
                        a, v = op[1], tex[op[2]][at(x, y, *op[3])]
                        r = [r[c] + (a[c] * v[0] + a[4 + c] * v[1] + a[8 + c] * v[2] + a[12 + c] * v[3]) for c in range(4)]
                    elif k == 'prelu':
                        r = [max(r[c], 0.0) + op[1][c] * min(r[c], 0.0) for c in range(4)]
                    elif k == 'scaled':
                        v = tex[op[2]][y * W + x]
                        r = [r[c] * op[1] + v[c] for c in range(4)]
                    elif k == 'plus':
                        v = tex[op[1]][y * W + x]
                        r = [r[c] + v[c] for c in range(4)]
                    elif k == 'plusluma':
                        v = luma[y * W + x]
                        r = [r[c] + v for c in range(4)]
                out.append(r)
        tex[p['save']] = out
    t = tex[passes[-1]['shuffle']]
    return [min(max(t[(y // 2) * W + x // 2][(y % 2) * 2 + x % 2], 0.0), 1.0) for y in range(2 * H) for x in range(2 * W)]


def main():
    shader, out = sys.argv[1:3]
    summary, passes = strict_reader().read(shader)
    codes = picture()
    luma = run(passes, [c / 65535.0 for c in codes])
    sha = hashlib.sha256(open(shader, 'rb').read()).hexdigest()
    with open(out, 'w', encoding='ascii', newline='\n') as f:
        f.write('# The reference of upscale_acnet_test.c, made by acnet_ref.py: the picture of the test (its luma, codes of\n'
                '# 16 bits) and the luma that ACNet f8b8 gives it, twice its size, computed in double precision.\n'
                '# %s\n' % summary)
        f.write('shader-sha256 %s\n' % sha)
        f.write('size %d %d\n' % (W, H))
        f.write('codes\n')
        for y in range(H):
            f.write(' '.join(str(c) for c in codes[y * W:(y + 1) * W]) + '\n')
        f.write('luma\n')
        for y in range(2 * H):
            f.write(' '.join('%.7f' % v for v in luma[y * 2 * W:(y + 1) * 2 * W]) + '\n')
    print('ACNET-REF %s: %dx%d, luma %dx%d from %s' % (out, W, H, 2 * W, 2 * H, sha[:12]))


if __name__ == '__main__':
    main()
