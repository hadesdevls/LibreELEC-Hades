#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A measurement, not a check of the battery: what an eye of a 3D film loses in side by side (half), by the filter that
# makes it half as wide, once the display has made it whole again. Each picture (its luma, 8 bits) is halved between
# its columns by each filter, in light or in its codes, stretched to its width by a display that knows nothing of the
# filter (bilinear, Catmull-Rom, Lanczos of radius 3: in the codes, as displays do), and compared with itself:
#
#   code     the error in codes (RMS, of 255); light: the error in light (RMS, of the picture's own)
#   halo     what is brighter or darker than everything within 3 columns of the picture (mean, and 99.9 %; of 255)
#   moves    how much the result changes when the picture moves by one column, half a pair (RMS, of 255): the shimmer of
#            fine detail in motion
#   bright   the light left in the brightest 1 % of the picture; stars: in a field of single bright columns
#
# Kodi's "bilinear" at exactly 2:1 is the average of each pair, in codes; its Lanczos3 keeps its taps at the size of the
# source. The Dolby Vision bridge has libplacebo's Hermite filter, widened, in light. "within 4": held between the
# darkest and the brightest of the four columns in the middle.
#
#   narrowed_eye.py <width> <height> <luma, 8 bits, limited range>...
#
# The figures of docs/how-it-works.md are of 13 pictures of samples/open-movie_2k24p_HDR_P3PQ.mp4 (2048x858, from 0:40 to
# 10:00; its codes taken once for gamma 2.4 and once for the PQ that they are), every fourth row. Only numpy is needed.
import sys
import numpy as np


def cubic(b, c):
    def f(x):
        x = abs(x)
        near = ((12 - 9 * b - 6 * c) * x**3 + (-18 + 12 * b + 6 * c) * x**2 + 6 - 2 * b) / 6
        far = ((-b - 6 * c) * x**3 + (6 * b + 30 * c) * x**2 + (-12 * b - 48 * c) * x + 8 * b + 24 * c) / 6
        return np.where(x < 1, near, np.where(x < 2, far, 0))
    return f, 2


KERNELS = {
    'average': (lambda x: np.where(abs(x) <= .5, 1., 0), .5),
    'bilinear': (lambda x: np.maximum(0, 1 - abs(x)), 1),
    'hermite': (lambda x: np.where(abs(x) < 1, 2 * abs(x)**3 - 3 * x * x + 1, 0), 1),
    'catmull': cubic(0, .5),
    'lanczos3': (lambda x: np.where(abs(x) < 3, np.sinc(x) * np.sinc(x / 3), 0), 3),
}
# (name, kernel, widened to the pair: 2, or not: 1, in light, held within so many columns: 0 not)
FILTERS = [
    ('Hermite, light (the bridge)', 'hermite', 2, True, 0),
    ('average, light', 'average', 2, True, 0),
    ('Catmull-Rom, light', 'catmull', 2, True, 0),
    ('Catmull-Rom, light, within 4', 'catmull', 2, True, 4),
    ('Lanczos3, light', 'lanczos3', 2, True, 0),
    ('Lanczos3, light, within 4', 'lanczos3', 2, True, 4),
    ('Lanczos3, codes', 'lanczos3', 2, False, 0),
    ('average, codes (Kodi, bilinear)', 'average', 2, False, 0),
    ('Lanczos3 x1, codes (Kodi, Lanczos3)', 'lanczos3', 1, False, 0),
]
TRANSFERS = {}


def transfer(f):
    TRANSFERS[f.__name__] = f()
    return f


@transfer
def gamma24():
    return lambda v: np.clip(v, 0, 1)**2.4, lambda l: np.maximum(l, 0)**(1 / 2.4)


@transfer
def pq():
    c1, c2, c3, m1, m2 = .8359375, 18.8515625, 18.6875, .1593017578125, 78.84375

    def light(v):
        v = np.clip(v, 0, 1)**(1 / m2)
        return (np.maximum(v - c1, 0) / (c2 - c3 * v))**(1 / m1)

    def code(l):
        l = np.maximum(l, 0)**m1
        return ((c1 + c2 * l) / (1 + c3 * l))**m2
    return light, code


def halve(a, kernel, widened, within):
    f, r = KERNELS[kernel]
    n = int(np.ceil(r * widened))
    w = f((np.arange(-n, n) + .5) / widened)
    w = w / w.sum()
    p = np.pad(a, ((0, 0), (n - 1, n - 1)), 'edge')
    half = a.shape[1] // 2
    out = sum(k * p[:, i::2][:, :half] for i, k in enumerate(w))
    if within:
        p = np.pad(a, ((0, 0), (within // 2 - 1,) * 2), 'edge')
        near = np.stack([p[:, k::2][:, :half] for k in range(within)])
        out = np.clip(out, near.min(0), near.max(0))
    return out


def stretch(a, kernel):
    f, r = KERNELS[kernel]
    p = np.pad(a, ((0, 0), (r + 1, r + 1)), 'edge')
    out = np.empty((a.shape[0], a.shape[1] * 2))
    for s, t in ((0, -.25), (1, .25)):
        at = np.arange(-r - 1, r + 2)
        w = f(at - t)
        w = w / w.sum()
        out[:, s::2] = sum(k * p[:, r + 1 + i:r + 1 + i + a.shape[1]] for i, k in zip(at, w) if k)
    return np.clip(out, 0, 1)


def main():
    width, height = int(sys.argv[1]), int(sys.argv[2])
    pictures = []
    for f in sys.argv[3:]:
        luma = np.fromfile(f, 'u1', width * height).reshape(height, width)[::4]
        pictures.append(np.clip((luma.astype(float) - 16) / 219, 0, 1))
    stars = np.full((200, 2000), .12)
    stars[np.random.default_rng(1).random(stars.shape) < 1 / 40] = .72
    for name, (light, code) in TRANSFERS.items():
        print('%-36s %14s %15s  halo mean, 99.9 %%  %13s  bright  stars' % (name, 'code', 'light', 'moves'))
        first = None
        for label, kernel, widened, in_light, within in FILTERS:
            def eye(a):
                h = halve(light(a) if in_light else a, kernel, widened, within)
                return np.clip(code(h) if in_light else h, 0, 1)
            rows = []
            for a in pictures:
                p = np.pad(a, ((0, 0), (3, 3)), 'edge')
                near = np.stack([p[:, i:i + a.shape[1]] for i in range(7)])
                low, high, la = near.min(0), near.max(0), light(a)
                top = a >= np.percentile(a, 99)
                still, moved = eye(a), eye(np.roll(a, 1, 1))
                for display in ('bilinear', 'catmull', 'lanczos3'):
                    o, m = stretch(still, display), np.roll(stretch(moved, display), -1, 1)
                    lo, halo = light(o), np.maximum(np.maximum(o - high, low - o), 0) * 255
                    rows.append((np.sqrt(((o - a)**2).mean()) * 255,
                                 np.sqrt(((lo - la)**2).mean() / (la**2).mean()) * 100, halo.mean(),
                                 np.percentile(halo, 99.9), np.sqrt(((o - m)[:, 16:-16]**2).mean()) * 255,
                                 lo[top].mean() / la[top].mean()))
            r = np.mean(rows, 0)
            first = r if first is None else first
            by = lambda i: (r[i], (r[i] / first[i] - 1) * 100)
            print('%-36s %6.3f %+6.1f%% %6.2f%% %+6.1f%%  %8.4f %8.2f  %6.3f %+5.0f%%  %6.3f  %5.3f' % (
                (label,) + by(0) + by(1) + (r[2], r[3]) + by(4) +
                (r[5], light(stretch(eye(stars), 'catmull')).mean() / light(stars).mean())), flush=True)


if __name__ == '__main__':
    main()
