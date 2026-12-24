# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""LibreELEC Hades, TEST ONLY: the reference of the curve of Dolby Vision mapped to SDR that keeps the shadows (stage
sdrshadows), computed apart from the bridge, in double precision, from libplacebo's BT.2390 and spline (tone_mapping.c)
with the parameters that the test printed for each table, and from what LibreELEC Hades defines on them. A is the
scene's average in 12-bit PQ codes, P the spline's pivot (the average, within the part of the scene that libplacebo
takes a pivot in):
  the spline's knee adaptation goes from 0.20 at A = 1000 to 0.45 at 1500;
  h, from 1 at A = 1400 to 0 at 2200; g, from 0 at A = 2000 to 0.6 at 2400;
  t = (x / P - 0.4) / (1.25 - 0.4), held to 0..1; s = h (1 - t^2 (3 - 2 t));
  the output is spline + (s + (1 - s) g) (BT.2390 - spline).
Every value of each table printed by sdrshadows_test ("lut" lines) is checked against it.
usage: sdrshadows_ref.py <log of sdrshadows_test>"""
import re
import sys

TOL = 2.5e-5  # PQ (0.1 of a 12-bit code): single against double precision
mix = lambda a, b, t: a + (b - a) * t  # noqa: E731
clamp = lambda v, lo, hi: min(max(v, lo), hi)  # noqa: E731


def way(a, start, end, first, last):
    return mix(first, last, clamp((a - start) / (end - start), 0, 1))


def bt2390(x, p):
    lo, hi = p["in_min"], p["in_max"]
    rin = lambda v: (v - lo) / (hi - lo)  # noqa: E731
    min_lum, max_lum, off = rin(p["out_min"]), rin(p["out_max"]), p["offset"]
    ks = (1 + off) * max_lum - off
    bp = min(1 / min_lum, 4) if min_lum > 0 else 4
    gain = 1 / (1 + min_lum / max_lum * (1 - max_lum) ** bp) if max_lum < 1 else 1
    v = rin(x)
    if ks < 1 and v >= ks:
        t = (v - ks) / (1 - ks)
        v = (2 * t ** 3 - 3 * t ** 2 + 1) * ks + (t ** 3 - 2 * t ** 2 + t) * (1 - ks) + (3 * t ** 2 - 2 * t ** 3) * max_lum
    if v < 1:
        v += min_lum * (1 - v) ** bp
        v = gain * (v - min_lum) + min_lum
    return v * (hi - lo) + lo


def pivots(p, adaptation):
    lo, hi, dlo, dhi = p["in_min"], p["in_max"], p["out_min"], p["out_max"]
    src = clamp(p["in_avg"], mix(lo, hi, p["kmin"]), mix(lo, hi, p["kmax"]))
    adapted = mix(dlo, dhi, (src - lo) / (hi - lo))
    t = clamp((src - dlo) / (mix(dlo, dhi, p["kmin"]) - dlo), 0, 1)
    adaptation = mix(1, adaptation, t * t * (3 - 2 * t))
    return src, max(mix(min(src, mix(dlo, dhi, p["kmax"])), adapted, adaptation), mix(dlo, dhi, p["kmin"]))


def spline(x, p, src, dst):
    ratio = clamp(p["tuning"] * (p["in_max"] / p["out_max"] - 1), p["least"], 1 + p["least"])
    slope = ((dst - p["out_min"]) / (src - p["in_min"])) ** ((1 - p["contrast"]) * ratio)
    in_min, in_max, out_min, out_max = p["in_min"] - src, p["in_max"] - src, p["out_min"] - dst, p["out_max"] - dst
    xu = 0.9 * p["shoulder"] * out_max / slope if slope * in_max > out_max else 0
    yu = slope * xu
    x -= src
    if x > xu:
        q = (slope * (in_max - xu) - (out_max - yu)) / ((out_max - yu) * (in_max - xu))
        return dst + yu + slope * (x - xu) / (1 + q * (x - xu))
    if x > 0:
        return dst + slope * x
    return dst + slope * x / (1 + (slope * in_min - out_min) / (out_min * in_min) * x)


def curve(x, p):
    a = p["in_avg"] * 4095
    src, dst = pivots(p, way(a, 1000, 1500, 0.20, 0.45))
    t = clamp((x / src - 0.4) / (1.25 - 0.4), 0, 1)
    s = way(a, 1400, 2200, 1, 0) * (1 - t * t * (3 - 2 * t))
    y = spline(x, p, src, dst)
    y += (s + (1 - s) * way(a, 2000, 2400, 0, 0.6)) * (bt2390(x, p) - y)
    return clamp(y, p["out_min"], p["out_max"])


N = r"(\S+)"
CASE = re.compile(rf"^case {N} in {N} {N} {N} out {N} {N} n (\d+) knee {N} {N} {N} spline {N} {N} {N} {N}$")
LUT = re.compile(rf"^lut {N} (\d+) {N}$")


def main():
    cases, luts = {}, {}
    for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
        m = CASE.match(line.strip())
        if m:
            keys = ("in_min", "in_max", "in_avg", "out_min", "out_max", "n", "offset", "kmin", "kmax", "contrast",
                    "shoulder", "tuning", "least")
            cases[m[1]] = {k: float(v) for k, v in zip(keys, m.groups()[1:])}
            continue
        m = LUT.match(line.strip())
        if m:
            luts.setdefault(m[1], {})[int(m[2])] = float(m[3])
    failed, worst_all = 0, 0.0
    for name, p in cases.items():
        t, n = luts.get(name, {}), int(p["n"])
        worst = max((abs(t.get(i, 9) - curve(mix(p["in_min"], p["in_max"], i / (n - 1)), p)) for i in range(n)), default=9)
        worst_all = max(worst_all, worst)
        ok = worst <= TOL and len(t) == n
        failed += not ok
        print("%s %s: %d values, worst %.4f codes from the reference" % ("ok:  " if ok else "FAIL:", name, len(t), worst * 4095))
    failed += not cases
    print("REF worst %.4f codes over %d tables" % (worst_all * 4095, len(cases)))
    print("PASSED: 0 failed" if not failed else "FAILED: %d failed" % failed)
    return 1 if failed else 0


sys.exit(main())
