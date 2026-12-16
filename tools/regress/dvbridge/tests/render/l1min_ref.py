# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""LibreELEC Hades, TEST ONLY: the reference of the response of Dolby Vision mapped to SDR to the scene's minimum
(stage l1min), computed apart from the bridge, in double precision: libplacebo's BT.2390 (tone_mapping.c, bt2390(): the
hermite spline above the knee KS = (1 + offset) maxLum - offset, then its black point adaptation), with the parameters
the test printed for each table, and on it the response as LibreELEC Hades defines it:
  S = min(minimum, A - (e(A) - e(0))), A the scene's average;
  from S to A, e(phi(x)) with phi(x) = x - S (1 - t)^2, t = (x - S) / (A - S);
  under S, the line through (S, e(0)) of slope (e(8 codes) - e(0)) / 8 codes x (1 + 2 S / (A - S)), not below 0;
  from A up, e(x);
the values then held to the display's range, as libplacebo holds them. Every value of each table printed by
l1min_test ("lut" lines) is checked against it.
usage: l1min_ref.py <log of l1min_test>"""
import re
import sys

TOL = 2.5e-5  # PQ (0.1 of a 12-bit code): single against double precision


def bt2390(x, p):
    lo, hi = p["in_min"], p["in_max"]
    rin = lambda v: (v - lo) / (hi - lo)  # noqa: E731
    min_lum, max_lum, off = rin(p["out_min"]), rin(p["out_max"]), p["knee"]
    ks = (1 + off) * max_lum - off
    bp = min(1 / min_lum, 4) if min_lum > 0 else 4
    gain_inv = 1 + min_lum / max_lum * (1 - max_lum) ** bp
    gain = 1 / gain_inv if max_lum < 1 else 1
    v = rin(x)
    if ks < 1:
        tb = (v - ks) / (1 - ks)
        pb = (2 * tb ** 3 - 3 * tb ** 2 + 1) * ks + (tb ** 3 - 2 * tb ** 2 + tb) * (1 - ks) + (-2 * tb ** 3 + 3 * tb ** 2) * max_lum
        v = v if v < ks else pb
    if v < 1:
        v += min_lum * (1 - v) ** bp
        v = gain * (v - min_lum) + min_lum
    return v * (hi - lo) + lo


def response(x, p):
    lo, a = p["in_min"], p["in_avg"]
    e = lambda v: bt2390(v, p)  # noqa: E731
    e0, e8, ea = e(lo), e(lo + 8 / 4095), e(a)
    s = min(p["code"] / 4095, a - (ea - e0))
    if not (a > lo and s > lo and s < a):
        y = e(x)
    elif x < s:
        y = max(e0 + (x - s) * (e8 - e0) / (8 / 4095) * (1 + 2 * s / (a - s)), 0.0)
    elif x < a:
        u = 1 - (x - s) / (a - s)
        y = e(max(x - s * u * u, lo))
    else:
        y = e(x)
    return min(max(y, p["out_min"]), p["out_max"]), s


CASE = re.compile(r"^case (\S+) fn (\S+) knee (\S+) in (\S+) (\S+) (\S+) out (\S+) (\S+) n (\d+) code (\d+) changed (\d+)$")
LUT = re.compile(r"^lut (\S+) (\d+) (\S+)$")


def main():
    cases, luts = {}, {}
    for line in open(sys.argv[1], encoding="utf-8", errors="replace"):
        m = CASE.match(line.strip())
        if m:
            g = m.groups()
            cases[g[0]] = {"fn": g[1], "knee": float(g[2]), "in_min": float(g[3]), "in_max": float(g[4]),
                           "in_avg": float(g[5]), "out_min": float(g[6]), "out_max": float(g[7]), "n": int(g[8]),
                           "code": int(g[9]), "changed": int(g[10])}
            continue
        m = LUT.match(line.strip())
        if m:
            luts.setdefault(m.group(1), {})[int(m.group(2))] = float(m.group(3))
    failed = 0
    worst_all = 0.0
    responded = 0
    for name, p in cases.items():
        t = luts.get(name, {})
        n = p["n"]
        worst, s = 0.0, 0.0
        for i in range(n):
            x = p["in_min"] + (p["in_max"] - p["in_min"]) * i / (n - 1)
            ref, s = response(x, p)
            if i not in t:
                worst = float("inf")
                break
            worst = max(worst, abs(t[i] - ref))
        worst_all = max(worst_all, worst)
        responded += s > p["in_min"] and s < p["in_avg"]
        ok = worst <= TOL and len(t) == n
        failed += not ok
        print("%s %s: %d values, the reference's S %.1f codes, %d changed by the bridge, worst %.4f codes from the reference"
              % ("ok:  " if ok else "FAIL:", name, len(t), s * 4095, p["changed"], worst * 4095))
    ok = len(cases) > 0 and responded > 0
    failed += not ok
    print("%s cases: %d tables, %d of them with a response (S above 0)" % ("ok:  " if ok else "FAIL:", len(cases), responded))
    print("REF worst %.4f codes over %d tables" % (worst_all * 4095, len(cases)))
    print(("PASSED: 0 failed" if not failed else "FAILED: %d failed" % failed))
    return 1 if failed else 0


sys.exit(main())
