#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# hand_check.py, for hand_test.c: makes the chart, the list of cases and their files (make), and works out every case in
# double precision, with arithmetic of its own, from the picture drawn with nothing set (check): how far each is in
# Delta E ITP (ITU-R BT.2124), on average and at the worst.
#
# Usage: hand_check.py make <folder> | hand_check.py check <folder> <out folder> <log of hand_test>
import math
import os
import re
import sys

import numpy as np

W, H, STRIDE = 3840, 2160, 5
RAMP = 256  # rows of greys at the top
BLOCK = 16
COLOURS = ("red", "yellow", "green", "cyan", "blue", "magenta")
XY = {"bt709": (0.640, 0.330, 0.300, 0.600, 0.150, 0.060, 0.3127, 0.3290),
      "p3": (0.680, 0.320, 0.265, 0.690, 0.150, 0.060, 0.3127, 0.3290),
      "bt2020": (0.708, 0.292, 0.170, 0.797, 0.131, 0.046, 0.3127, 0.3290)}
# a projector's, measured: inside BT.2020, across DCI-P3
OWN = (0.665, 0.325, 0.255, 0.700, 0.148, 0.052, 0.3127, 0.3290)
OWN_SDR = (0.625, 0.335, 0.310, 0.585, 0.155, 0.070, 0.3127, 0.3290)


# ----------------------------------------------------------------------------------------------- arithmetic
def pq_of(nits):  # SMPTE ST 2084
    y = np.power(np.maximum(nits, 0.0) / 10000.0, 1305.0 / 8192.0)
    return np.power((107.0 / 128.0 + 2413.0 / 128.0 * y) / (1.0 + 2392.0 / 128.0 * y), 2523.0 / 32.0)


def nits_of(pq):
    e = np.power(np.maximum(pq, 0.0), 32.0 / 2523.0)
    return 10000.0 * np.power(np.maximum(e - 107.0 / 128.0, 0.0) / (2413.0 / 128.0 - 2392.0 / 128.0 * e), 8192.0 / 1305.0)


def rgb_xyz(xy):
    p = np.array(xy, dtype=np.float64).reshape(4, 2)
    m = np.stack([p[:, 0] / p[:, 1], np.ones(4), (1 - p[:, 0] - p[:, 1]) / p[:, 1]])
    return m[:, :3] * np.linalg.solve(m[:, :3], m[:, 3])


LMS = np.array([[1688, 2146, 262], [683, 2951, 462], [99, 309, 3688]]) / 4096.0
ICTCP = np.array([[2048, 2048, 0], [6610, -13613, 7003], [17933, -17390, -543]]) / 4096.0


def itp(light, xy):  # light: cd/m2 in the primaries xy
    m = LMS @ np.linalg.inv(rgb_xyz(XY["bt2020"])) @ rgb_xyz(xy)
    v = pq_of(light @ m.T) @ ICTCP.T
    return v * np.array([1.0, 0.5, 1.0])


def unitp(v, xy):
    lms = nits_of((v * np.array([1.0, 2.0, 1.0])) @ np.linalg.inv(ICTCP).T)
    return lms @ np.linalg.inv(LMS @ np.linalg.inv(rgb_xyz(XY["bt2020"])) @ rgb_xyz(xy)).T


class Way:
    """a way that a picture goes out: its signal, its peak, its primaries and those of the display"""

    def __init__(self, line):
        m = re.match(r"route (\S+): (pq|gamma), peak (\S+) cd/m2, black (\S+), gain (\d), source (\S+)$", line)
        self.name, self.pq = m.group(1), m.group(2) == "pq"
        self.peak, self.black, self.gain, self.source = (float(m.group(k)) for k in (3, 4, 5, 6))
        self.container = XY["bt2020" if self.pq else "bt709"]
        self.gamut = XY["p3" if self.pq and self.name != "asis" else "bt2020" if self.pq else "bt709"]

    def light(self, v):
        return nits_of(v) if self.pq else np.power(np.maximum(v, 0.0), 2.4) * self.peak

    def signal(self, light):
        return pq_of(light) if self.pq else np.power(np.maximum(light, 0.0) / self.peak, 1 / 2.4)

    def delta(self, a, b):
        return 720.0 * np.sqrt(np.sum((itp(self.light(a), self.container) - itp(self.light(b), self.container)) ** 2, -1))


# ----------------------------------------------------------------------------------------------- the fine adjustment
def daylight(kelvin):  # CIE 15, with the c2 of today
    t = 1000.0 / (kelvin * 1.4388 / 1.4380)
    x = (0.244063 + 0.09911 * t + 2.9678 * t**2 - 4.6070 * t**3 if kelvin <= 7000 else
         0.237040 + 0.24748 * t + 1.9018 * t**2 - 2.0064 * t**3)
    return np.array([x, -3.0 * x * x + 2.870 * x - 0.275])


def uv(xy):
    d = -2 * xy[0] + 12 * xy[1] + 3
    return np.array([4 * xy[0] / d, 6 * xy[1] / d])


def white_xy(kelvin, tint):
    xy = np.array([0.3127, 0.3290]) + daylight(kelvin) - daylight(6500.0)
    if tint:
        along = uv(daylight(kelvin + 50.0)) - uv(daylight(kelvin - 50.0))
        along /= np.linalg.norm(along)
        at = uv(xy) + 0.001 * tint * np.array([along[1], -along[0]])
        d = 2 * at[0] - 8 * at[1] + 4
        xy = np.array([3 * at[0] / d, 2 * at[1] / d])
    return xy


def fine(way, c, k):
    xy = white_xy(k.get("temperature", 6500.0), k.get("tint", 0.0))
    white = np.linalg.solve(rgb_xyz(way.container), np.array([xy[0] / xy[1], 1.0, (1 - xy.sum()) / xy[1]]))
    factor = np.maximum(white, 0) / white.max() * np.array([1 + k.get(n, 0.0) / 100 for n in ("red", "green", "blue")])
    factor = factor / max(factor.max(), 1.0) * (1 + k.get("white", 0.0) / 100)
    if not any(k.get(n) for n in ("temperature", "tint", "red", "green", "blue", "white")):
        factor = np.ones(3)
    top = float(pq_of(way.peak)) if way.pq else 1.0
    g = 2.4
    v = top * np.power(np.clip(c, 0, 1) / top, (g + k.get("gamma", 0.0)) / g)
    v = pq_of(nits_of(v) * factor) if way.pq else v * factor ** (1 / g)
    full = pq_of(way.peak * factor) if way.pq else factor ** (1 / g)
    low = np.array([k.get("black", 0.0) + k.get(n, 0.0) for n in ("redlow", "greenlow", "bluelow")]) / 100
    return np.clip(v + low * (1 - np.minimum(v / full, 1)) ** 2, 0, 1)


# ----------------------------------------------------------------------------------------------- the colour
HUES = dict(zip(COLOURS, (102.0, 164.0, 200.0, 267.0, 310.0, 47.0)))


def harmonic(x, y):  # the slopes at each point of a curve that never turns back (Fritsch and Butland), of a period
    n = len(x)
    wide = np.roll(x, -1) - x
    rise = np.roll(y, -1) - y
    wide[-1] += 360.0
    rise[-1] += 360.0
    rise = np.maximum(rise / wide, 0.0)
    s = np.zeros(n)
    for i in range(n):
        a, b = wide[i - 1], wide[i]
        if rise[i - 1] > 0 and rise[i] > 0:
            s[i] = 3 * (a + b) / ((2 * b + a) / rise[i - 1] + (b + 2 * a) / rise[i])
    return wide, s


def colour(way, c, k):
    order = sorted(COLOURS, key=HUES.get)
    at = np.array([HUES[n] for n in order])
    to = at + k.get("hue", 0.0) + np.array([k.get("hue-" + n, 0.0) for n in order])
    wide = np.append(at[1:], at[0] + 360) - at
    for _ in range(200):
        for i in range(6):
            j = (i + 1) % 6
            less = 0.25 * wide[i] - (to[j] + (360 if i == 5 else 0) - to[i])
            if less > 0:
                to[i] -= less / 2
                to[j] += less / 2
    wide, slope = harmonic(at.copy(), to.copy())
    more = (1 + k.get("saturation", 0.0) / 100) * np.array([1 + k.get("sat-" + n, 0.0) / 100 for n in order])
    light = way.light(c)
    v = itp(light, way.container)
    hue = np.degrees(np.arctan2(v[..., 2], v[..., 1])) % 360.0
    i = np.searchsorted(at, hue, side="right") - 1
    far = np.where(i < 0, hue + 360 - at[5], hue - at[np.maximum(i, 0)])
    i = np.where(i < 0, 5, i)
    j = (i + 1) % 6
    t = far / wide[i]
    ends = to[j] + np.where(i == 5, 360, 0)
    new = (to[i] * (1 + 2 * t) * (1 - t) ** 2 + ends * t * t * (3 - 2 * t) +
           wide[i] * t * (1 - t) * (slope[i] * (1 - t) - slope[j] * t))
    more = more[i] + (more[j] - more[i]) * t * t * (3 - 2 * t)
    moved = np.radians(new - np.where(i == 5, np.where(hue < at[0], hue + 360, hue), hue))
    peak, y = way.peak, rgb_xyz(way.gamut)[1]
    before = light @ (np.linalg.inv(rgb_xyz(way.gamut)) @ rgb_xyz(way.container)).T

    def turned(by):
        w = np.stack([v[..., 0], by * (v[..., 1] * np.cos(moved) - v[..., 2] * np.sin(moved)),
                      by * (v[..., 1] * np.sin(moved) + v[..., 2] * np.cos(moved))], -1)
        lms = nits_of(np.clip((w * np.array([1.0, 2.0, 1.0])) @ np.linalg.inv(ICTCP).T, 0, 1))
        return lms @ np.linalg.inv(LMS @ np.linalg.inv(rgb_xyz(XY["bt2020"])) @ rgb_xyz(way.gamut)).T

    # the hue, and less saturation: what would be less than nothing goes back towards the grey of the luminance that it had, from four fifths
    # of the way on
    grey = np.clip(before @ y, 0, peak)[..., None]
    reach = lambda rgb: np.maximum((grey - rgb) / np.maximum(grey, 1e-5), 0).max(-1)
    first = rgb = turned(np.minimum(more, 1.0))
    r, was = reach(rgb), reach(before)
    over = np.maximum(r - 0.8, 0) * 5
    most = np.maximum(was, np.where(r > 0.8, 0.8 + 0.2 * over / (1 + over), r))
    rgb = np.maximum(grey + (rgb - grey) * np.where(r > most, most / np.maximum(r, 1e-12), 1.0)[..., None], 0)
    # more saturation: as far as there is room before one of the three has nothing left
    way_ = turned(np.maximum(more, 1.0)) - first
    way_[more <= 1] = 0
    room = np.where(way_ < 0, (rgb + 0.02 * rgb.max(-1, keepdims=True)) / np.maximum(-way_, 1e-8), 100.0).min(-1)
    room = np.minimum(room, 100.0)
    rgb = np.maximum(rgb + way_ * (room / (1 + room**4) ** 0.25)[..., None], 0)
    # past the peak: the light of the three taken down
    rgb = rgb * np.minimum(1.0, peak / np.maximum(rgb.max(-1), 1e-8))[..., None]
    out = way.signal(np.maximum(rgb @ (np.linalg.inv(rgb_xyz(way.container)) @ rgb_xyz(way.gamut)).T, 0))
    s = np.clip((c.max(-1) - c.min(-1)) / 0.004, 0, 1)[..., None]
    return c + (out - c) * s * s * (3 - 2 * s)


# ----------------------------------------------------------------------------------------------- the curve
def points_curve(points, end, x):  # through (0, 0), the points in PQ and (1, end)
    px = np.array([0.0] + [float(pq_of(a)) for a, _ in points])
    py = np.array([0.0] + [float(pq_of(b)) if b > 0 else 0.0 for _, b in points])
    if px[-1] < 1:
        px, py = np.append(px, 1.0), np.append(py, max(end, py[-1]))
    w, r = np.diff(px), np.diff(py) / np.diff(px)
    s = np.zeros(len(px))
    s[0], s[-1] = r[0], r[-1]
    for i in range(1, len(px) - 1):
        if r[i - 1] > 0 and r[i] > 0:
            s[i] = 3 * (w[i - 1] + w[i]) / ((2 * w[i] + w[i - 1]) / r[i - 1] + (w[i] + 2 * w[i - 1]) / r[i])
    x = np.clip(x, 0, 1)
    i = np.clip(np.searchsorted(px, x, side="right") - 1, 0, len(w) - 1)
    t = (x - px[i]) / w[i]
    return (py[i] * (1 + 2 * t) * (1 - t) ** 2 + py[i + 1] * t * t * (3 - 2 * t) +
            w[i] * t * (1 - t) * (s[i] * (1 - t) - s[i + 1] * t))


def knee_curve(x, knee, most, peak):  # one that leaves the picture at the knee and ends at the peak
    if most <= peak:
        return np.minimum(x, peak)
    t = np.clip((x - knee) / (most - knee), 0, 1)
    c = (most - knee) / (peak - knee)
    return np.where(x <= knee, x, knee + (peak - knee) * c * t / (1 + (c - 1) * t))


def parse_points(text):
    return [tuple(float(v) for v in p.split(":")) for p in text.split(",")]


def shape(k, x, base, most, peak):
    """x and base (a function: what the mapping's own curve gives) in PQ; most: the brightest of the scene"""
    if "filmblack" in k:  # (the black of the film, before everything: all of it at black, and less and less above)
        x = np.maximum(x - k["filmblack"] * ((1 - x) / (1 - k["filmblack"])) ** 16, 0)
    before = x
    if "over" in k:
        over = parse_points(k["over"])
        before = knee_curve(points_curve(over, 1.0, x), 0.75 * most, float(points_curve(over, 1.0, np.array(most))), most)
    y = np.clip(base(before), 0, peak)
    if "fixed" in k:
        made = float(pq_of(k["madefor"]))
        y = np.minimum(points_curve(parse_points(k["fixed"]), made, x), max(made, peak))
        y = knee_curve(y, 0.75 * peak, made, peak)
    elif k.get("start") and most > peak:
        s = k["start"]
        y = y + abs(s) * (knee_curve(before, (0.25 if s < 0 else 0.92) * peak, most, peak) - y)
    u = y / peak
    return y + peak * (0.5 * k.get("shadows", 0) * u * (1 - u) ** 4 + 0.8 * k.get("midtones", 0) * u**2 * (1 - u) ** 2 +
                       0.55 * k.get("shoulder", 0) * u**4 * (1 - u))


# ----------------------------------------------------------------------------------------------- the files
def curve_cal(x):  # greys.cal
    return np.clip(np.stack([x**1.03, x * (1 - 0.02 * np.sin(math.pi * x)), x**0.96 * 0.985], -1), 0, 1)


def table_colour(r, g, b):  # what a table of the files has at a point
    return np.stack([0.02 + 0.93 * r**1.05 + 0.03 * g * b, 0.01 + 0.95 * g + 0.02 * r * (1 - b), 0.97 * b**0.97 + 0.01 * r * g], -1)


def at_curve(points, c):
    x = np.linspace(0, 1, len(points))
    return np.stack([np.interp(c[..., i], x, points[:, i]) for i in range(3)], -1)


def at_cube(t, c, tetrahedral):  # t[r, g, b]
    n = t.shape[0]
    p = np.clip(c, 0, 1) * (n - 1)
    i = np.minimum(np.floor(p).astype(int), n - 2)
    f = p - i
    r, g, b = i[..., 0], i[..., 1], i[..., 2]
    if not tetrahedral:
        out = 0
        for k in range(8):
            d = (k & 1, k >> 1 & 1, k >> 2)
            w = np.prod([f[..., a] if d[a] else 1 - f[..., a] for a in range(3)], axis=0)
            out = out + w[..., None] * t[r + d[0], g + d[1], b + d[2]]
        return out
    order = np.argsort(-f, axis=-1, kind="stable")
    at = i.copy()
    out = t[r, g, b].copy()
    for step in range(3):
        a = order[..., step]
        prev = t[at[..., 0], at[..., 1], at[..., 2]]
        np.put_along_axis(at, a[..., None], np.take_along_axis(at, a[..., None], -1) + 1, -1)
        out += np.take_along_axis(f, a[..., None], -1) * (t[at[..., 0], at[..., 1], at[..., 2]] - prev)
    return out


def exponent(style, g, o=0.0):
    """the styles of <Exponent>, as the specification gives them"""
    g, o = (np.broadcast_to(np.asarray(v, dtype=np.float64), 3) for v in (g, o))
    if style.startswith("basic"):
        e = 1 / g if "Rev" in style else g

        def basic(x):
            p = np.power(np.abs(x), e)
            if "Mirror" in style:
                return np.sign(x) * p
            return np.where(x >= 0, p, x if "PassThru" in style else 0.0)
        return basic
    brk = o / (g - 1)
    slope = ((g - 1) / o) * np.power(o * g / ((g - 1) * (1 + o)), g)

    def curve(x):
        s = np.where(x < 0, -1.0, 1.0) if "Mirror" in style else 1.0
        v = x * s
        if "Rev" in style:
            return s * np.where(v >= brk * slope, (1 + o) * np.power(np.maximum(v, 0), 1 / g) - o, v / slope)
        return s * np.where(v >= brk, np.power(np.maximum(v + o, 0) / (1 + o), g), v * slope)
    return curve


TINY = 1.175494e-38


def logarithm(style, base=2.0, lins=1.0, lino=0.0, logs=1.0, logo=0.0, brk=None, lin=None):
    if style in ("log10", "log2"):
        return lambda x: (np.log10 if style == "log10" else np.log2)(np.maximum(x, TINY))
    if style in ("antiLog10", "antiLog2"):
        return lambda x: np.power(10.0 if style == "antiLog10" else 2.0, x)
    lins, lino, logs, logo = (np.broadcast_to(np.asarray(v, dtype=np.float64), 3) for v in (lins, lino, logs, logo))

    def to_log(x):
        return logs * np.log(np.maximum(lins * x + lino, TINY)) / math.log(base) + logo

    def to_lin(x):
        return (np.power(base, (x - logo) / logs) - lino) / lins
    if style == "linToLog":
        return to_log
    if style == "logToLin":
        return to_lin
    brk = np.broadcast_to(np.asarray(brk, dtype=np.float64), 3)
    slope = logs * lins / ((lins * brk + lino) * math.log(base)) if lin is None else np.broadcast_to(lin, 3)
    offset = to_log(brk) - slope * brk
    if style == "cameraLinToLog":
        return lambda x: np.where(x <= brk, slope * x + offset, to_log(x))
    return lambda x: np.where(x <= to_log(brk), (x - offset) / slope, to_lin(x))


def cdl(style, slope, offset, power, sat):
    slope, offset, power = (np.array(v) for v in (slope, offset, power))
    y = np.array([0.2126, 0.7152, 0.0722])

    def hold(x):
        return x if "NoClamp" in style else np.clip(x, 0, 1)

    def raised(x, p):
        return np.where(x < 0, x, np.power(np.maximum(x, 0), p))

    def mix(x, s):
        luma = (x @ y)[..., None]
        return luma + (x - luma) * s
    if style.startswith("Fwd"):
        return lambda x: hold(mix(raised(hold(x * slope + offset), power), sat))
    return lambda x: hold((raised(hold(mix(hold(x), 1 / sat)), 1 / power) - offset) / slope)


def number(v):
    return " ".join("%.9g" % a for a in np.asarray(v).reshape(-1))


def process(nodes, extra=""):
    return ('<?xml version="1.0" encoding="UTF-8"?>\n<!-- hand_check.py -->\n'
            '<ProcessList id="hades" name="by hand" compCLFversion="3.0" xmlns="urn:AMPAS:CLF:v3.0">\n'
            "  <Description>A test of LibreELEC Hades</Description>\n%s%s</ProcessList>\n" % (extra, "".join(nodes)))


def node(name, body, inside="32f", outside="32f", **attributes):
    more = "".join(' %s="%s"' % (k, v) for k, v in attributes.items())
    return '  <%s inBitDepth="%s" outBitDepth="%s"%s>\n%s\n  </%s>\n' % (name, inside, outside, more, body, name)


def params(name, *sets):
    return "".join("    <%s %s/>\n" % (name, " ".join('%s="%.12g"' % kv for kv in s.items())) for s in sets)


def clf_files():
    """name: (the text of the file, what it does)"""
    files = {}
    m = np.array([[0.92, 0.05, 0.02], [0.03, 0.94, 0.01], [0.01, 0.04, 0.90]])
    o = np.array([0.004, -0.003, 0.01])
    files["matrix.clf"] = (process([node("Matrix", '    <Array dim="3 4">%s</Array>' % number(np.column_stack([m, o])))]),
                           lambda c: np.clip(c @ m.T + o, 0, 1))
    # the depths say the scale of the numbers: 10 bits in, 12 bits out
    files["matrix-depths.clf"] = (process([node("Matrix", '    <Array dim="3 3">%s</Array>' % number(m * 4095 / 1023), "10i", "12i"),
                                           node("Range", "    <minInValue>409.5</minInValue><maxInValue>3685.5</maxInValue>\n"
                                                "    <minOutValue>0.05</minOutValue><maxOutValue>0.95</maxOutValue>", "12i", "32f")]),
                                  lambda c: np.clip(np.clip((c @ m.T - 0.1) * 0.9 / 0.8 + 0.05, 0.05, 0.95), 0, 1))
    files["range.clf"] = (process([node("Range", "    <minInValue>0.1</minInValue><maxInValue>0.8</maxInValue>\n"
                                        "    <minOutValue>-0.1</minOutValue><maxOutValue>1.1</maxOutValue>", style="noClamp"),
                                   node("Range", "    <maxInValue>0.9</maxInValue><maxOutValue>0.9</maxOutValue>")]),
                          lambda c: np.clip(np.minimum((c - 0.1) * 1.2 / 0.7 - 0.1, 0.9), 0, 1))
    for style in ("basicFwd", "basicRev", "basicMirrorFwd", "basicMirrorRev", "basicPassThruFwd", "basicPassThruRev"):
        # (what is under zero is seen by its sign: a matrix takes a piece under zero before, and lifts it after)
        f = exponent(style, (1.8, 2.2, 1.3))
        files["exp-%s.clf" % style] = (
            process([node("Matrix", '    <Array dim="3 4">1 0 0 -0.2 0 1 0 -0.2 0 0 1 -0.2</Array>'),
                     node("Exponent", params("ExponentParams", {"channel_": 0, "exponent": 1.8}, {"channel_": 1, "exponent": 2.2},
                                             {"channel_": 2, "exponent": 1.3}).replace('channel_="0"', 'channel="R"').replace(
                                                 'channel_="1"', 'channel="G"').replace('channel_="2"', 'channel="B"'), style=style),
                     node("Matrix", '    <Array dim="3 4">0.7 0 0 0.25 0 0.7 0 0.25 0 0 0.7 0.25</Array>')]),
            lambda c, f=f: np.clip(f(c - 0.2) * 0.7 + 0.25, 0, 1))
    for style in ("monCurveFwd", "monCurveRev", "monCurveMirrorFwd", "monCurveMirrorRev"):
        f = exponent(style, 2.4, 0.055)
        files["exp-%s.clf" % style] = (
            process([node("Matrix", '    <Array dim="3 4">1 0 0 -0.02 0 1 0 -0.02 0 0 1 -0.02</Array>'),
                     node("Exponent", params("ExponentParams", {"exponent": 2.4, "offset": 0.055}), style=style),
                     node("Matrix", '    <Array dim="3 4">0.8 0 0 0.1 0 0.8 0 0.1 0 0 0.8 0.1</Array>')]),
            lambda c, f=f: np.clip(f(c - 0.02) * 0.8 + 0.1, 0, 1))
    for a, b in (("log10", "antiLog10"), ("log2", "antiLog2")):
        # to a logarithm, a tenth taken there, and back
        f, g = logarithm(a), logarithm(b)
        s = 0.9
        files["log-%s.clf" % a] = (process([node("Matrix", '    <Array dim="3 4">0.9 0 0 0.05 0 0.9 0 0.05 0 0 0.9 0.05</Array>'),
                                            node("Log", "", style=a), node("Matrix", '    <Array dim="3 3">%s</Array>' % number(np.eye(3) * s)),
                                            node("Log", "", style=b)]),
                                   lambda c, f=f, g=g: np.clip(g(f(c * 0.9 + 0.05) * s), 0, 1))
    p = dict(logSideSlope=0.256663, logSideOffset=0.584555, linSideSlope=0.990110, linSideOffset=0.0100000)
    k = dict(lins=0.990110, lino=0.01, logs=0.256663, logo=0.584555)
    files["log-side.clf"] = (process([node("Log", params("LogParams", {"base": 10, **p}), style="linToLog"),
                                      node("Matrix", '    <Array dim="3 3">0.97 0 0 0 0.99 0 0 0 1.01</Array>'),
                                      node("Log", params("LogParams", {"base": 10, **p}), style="logToLin")]),
                             lambda c: np.clip(logarithm("logToLin", 10.0, **k)(logarithm("linToLog", 10.0, **k)(c) * [0.97, 0.99, 1.01]), 0, 1))
    kc = dict(k, brk=0.05)
    files["log-camera.clf"] = (process([node("Log", params("LogParams", {"base": 10, "linSideBreak": 0.05, **p}), style="cameraLinToLog"),
                                        node("Matrix", '    <Array dim="3 3">0.98 0 0 0 1 0 0 0 1.02</Array>'),
                                        node("Log", params("LogParams", {"base": 10, "linSideBreak": 0.05, "linearSlope": 2.2, **p}), style="cameraLogToLin")]),
                               lambda c: np.clip(logarithm("cameraLogToLin", 10.0, lin=2.2, **kc)(
                                   logarithm("cameraLinToLog", 10.0, **kc)(c) * [0.98, 1.0, 1.02]), 0, 1))
    grade = ((1.05, 0.98, 1.02), (-0.03, 0.01, 0.02), (1.1, 0.95, 1.05), 1.15)
    for style in ("Fwd", "Rev", "FwdNoClamp", "RevNoClamp"):
        f = cdl(style, *grade)
        body = ("    <SOPNode><Slope>%s</Slope><Offset>%s</Offset><Power>%s</Power></SOPNode>\n    <SatNode><Saturation>%s</Saturation></SatNode>"
                % tuple(number(v) for v in grade))
        files["cdl-%s.clf" % style] = (
            process([node("ASC_CDL", body, style=style), node("Matrix", '    <Array dim="3 4">0.8 0 0 0.1 0 0.8 0 0.1 0 0 0.8 0.1</Array>')]),
            lambda c, f=f: np.clip(f(c) * 0.8 + 0.1, 0, 1))
    x = np.linspace(0, 1, 513)
    curve = np.stack([x**0.9, x**1.1, 0.02 + 0.95 * x], -1)
    codes = np.round(curve * 65535)
    files["curve.clf"] = (process([node("LUT1D", '    <Array dim="513 3">\n%s\n</Array>' % "\n".join(number(v) for v in codes), "10i", "16i",
                                        interpolation="linear")]), lambda c, curve=codes / 65535: np.clip(at_curve(curve, c), 0, 1))
    one = np.float16(x[::8] ** 1.15)
    files["curve-halfs.clf"] = (process([node("LUT1D", '    <Array dim="65 1">\n%s\n</Array>' % number(one.view(np.uint16).astype(float)),
                                              "16f", "16f", rawHalfs="true")]),
                                lambda c, one=one: at_curve(np.repeat(one.astype(np.float64)[:, None], 3, 1), c))
    for n, name, how in ((17, "table17", None), (9, "table9", None), (9, "table9-tetra", "tetrahedral"), (9, "table9-tri", "trilinear")):
        g = np.linspace(0, 1, n)
        t = table_colour(*np.meshgrid(g, g, g, indexing="ij"))
        if n == 9:  # (bent, for the two ways to differ)
            t = np.clip(t + 0.05 * np.sin(np.arange(9**3 * 3).reshape(t.shape) * 1.7), 0, 1)
        codes = np.round(t * 4095)
        extra = {"interpolation": how} if how else {}
        files["%s.clf" % name] = (process([node("LUT3D", '    <Array dim="%d %d %d 3">\n%s\n</Array>' % (
            n, n, n, "\n".join(number(v) for v in codes.reshape(-1, 3))), "12i", "12i", **extra)]),
            lambda c, t=codes / 4095, how=how: at_cube(t, c, how == "tetrahedral"))
    # everything at once, in the order of the file
    files["many.clf"] = (process([node("Matrix", '    <Array dim="3 3">%s</Array>' % number(m)),
                                  node("Exponent", params("ExponentParams", {"exponent": 2.4, "offset": 0.055}), style="monCurveFwd"),
                                  node("LUT1D", '    <Array dim="513 3">\n%s\n</Array>' % "\n".join(number(v) for v in curve)),
                                  node("LUT3D", '    <Array dim="17 17 17 3">\n%s\n</Array>' % "\n".join(
                                      number(v) for v in table_colour(*np.meshgrid(*[np.linspace(0, 1, 17)] * 3, indexing="ij")).reshape(-1, 3)),
                                       interpolation="tetrahedral"),
                                  node("Exponent", params("ExponentParams", {"exponent": 2.4, "offset": 0.055}), style="monCurveRev")]),
                         lambda c: np.clip(exponent("monCurveRev", 2.4, 0.055)(at_cube(
                             table_colour(*np.meshgrid(*[np.linspace(0, 1, 17)] * 3, indexing="ij")),
                             at_curve(curve, exponent("monCurveFwd", 2.4, 0.055)(c @ m.T)), True)), 0, 1))
    return files


def refused():
    good = '    <Array dim="2 1">0 1</Array>'
    eye = '    <Array dim="3 3">1 0 0 0 1 0 0 0 1</Array>'
    return {
        "bad-half.clf": process([node("LUT1D", good, halfDomain="true")]),
        "bad-many.clf": process([node("Matrix", eye)] * 13),
        "bad-node.clf": process([node("Sharpen", eye)]),
        "bad-attribute.clf": process([node("Matrix", eye, bypass="true")]),
        "bad-version.clf": process([node("Matrix", eye)]).replace('"3.0"', '"4.0"'),
        "bad-doctype.clf": "<!DOCTYPE x [<!ENTITY a 'b'>]>\n" + process([node("Matrix", eye)]),
        "bad-count.clf": process([node("Matrix", eye.replace("1 0 0 0 1 0 0 0 1", "1 0 0 0 1 0 0 0"))]),
        "bad-number.clf": process([node("Matrix", eye.replace("1 0 0 0 1 0 0 0 1", "1 0 0 0 nan 0 0 0 1"))]),
        "bad-cube.clf": process([node("LUT3D", '    <Array dim="2 2 3 3">%s</Array>' % number(np.zeros(36)))]),
        "bad-between.clf": process([node("LUT1D", good, interpolation="cubic")]),
        "bad-depth.clf": process([node("Matrix", eye, "9i")]),
        "bad-style.clf": process([node("Log", "", style="log3")]),
        "bad-cut.clf": process([node("Matrix", eye)])[:-40],
        "bad-empty.clf": process([]),
        "bad-other.clf": "<html><body>nothing</body></html>\n",
    }


# ----------------------------------------------------------------------------------------------- the list
FINE = {"f-black": "black=2", "f-crush": "black=-2 redlow=-1", "f-white": "white=-30", "f-gamma": "gamma=0.2", "f-gammaless": "gamma=-0.35",
        "f-gain": "red=4 green=-2.5 blue=-8", "f-low": "redlow=0.7 greenlow=-0.5 bluelow=1.5", "f-warm": "temperature=5000",
        "f-cold": "temperature=8500 tint=-6", "f-tint": "tint=9",
        "f-all": "black=0.6 white=-12 gamma=0.12 red=-3 green=1 blue=2 redlow=0.3 greenlow=-0.2 bluelow=0.4 temperature=6100 tint=2.5"}
COLOUR = {"c-more": "saturation=30", "c-less": "saturation=-35", "c-none": "saturation=-100", "c-most": "saturation=100", "c-hue": "hue=12",
          "c-red": "sat-red=60", "c-green": "hue-green=-25 sat-green=-40", "c-skin": "hue-red=8 hue-yellow=-10",
          "c-cross": "hue-red=30 hue-yellow=-30 hue-cyan=30 hue-blue=-30",
          "c-all": "saturation=12 hue=-3 " + " ".join("sat-%s=%d hue-%s=%d" % (n, 40 * (-1) ** i, n, 9 * (-1) ** (i // 2)) for i, n in enumerate(COLOURS))}
SHAPE = {"s-early": "start=-0.8", "s-late": "start=0.8", "s-shoulder": "shoulder=0.9", "s-shoulderless": "shoulder=-0.9",
         "s-mid": "midtones=0.9", "s-midless": "midtones=-0.9", "s-shadows": "shadows=1", "s-shadowless": "shadows=-1",
         "s-over": "over=1:1.3,20:18,100:120,600:500", "s-fixed": "madefor=600 fixed=0.1:0.2,1:1.5,10:12,100:90,1000:400",
         "s-all": "start=-0.3 shoulder=0.5 midtones=-0.4 shadows=0.6 over=5:7,200:150",
         "s-raised": "filmblack=0.05", "s-raisedall": "filmblack=0.08 midtones=0.4 shadows=0.3 over=5:7,200:150"}
# (HAND_BRIEF: a few cases of each kind in four ways, for the altered variants; or in the ways that it names, or those cases)
BRIEF = {"sdr", "proj", "big", "gain"}
BRIEF_CASES = {"f-gamma", "f-low", "f-all", "c-hue", "c-most", "c-all", "greys", "chain", "file-table17", "file-table9", "s-mid", "s-shadows",
               "s-early", "s-over", "s-fixed", "s-all", "x-more", "own"}
FEW = ("s-early", "s-late", "s-mid", "s-shadows", "s-over", "s-fixed", "s-all", "s-raised", "s-raisedall")


def case_list():
    say = []
    for way in ("sdr", "proj", "asis"):
        say.append("route " + way)
        say += ["%s_%s %s" % (way, n, v) for n, v in {**FINE, **COLOUR}.items()]
        say.append("%s_greys greys=greys.cal" % way)
        say.append("%s_both file=table17.clf greys=greys.cal" % way)
        say.append("%s_chain %s %s file=table17.clf greys=greys.cal" % (way, FINE["f-all"], COLOUR["c-all"]))
        if way == "sdr":
            say += ["%s_file-%s file=%s" % (way, n[:-4], n) for n in clf_files()]
        if way != "asis":
            say += ["%s_%s %s" % (way, n, v) for n, v in SHAPE.items()]
            say += ["%s_x-less colour=-1" % way, "%s_x-more colour=1" % way]
        if way == "sdr":
            say.append("%s_own own=%s" % (way, ",".join("%g" % v for v in OWN_SDR)))
        if way == "proj":
            say.append("%s_own own=%s" % (way, ",".join("%g" % v for v in OWN)))
    for way in ("spline", "st2094", "big", "equal", "top", "black", "gain", "gainbig", "target", "expand", "plus", "hlg", "hlgsdr"):
        say.append("route " + way)
        # (a scene that the display shows whole has nowhere to start to compress)
        whole = way in ("big", "equal", "top", "expand", "hlg")
        say += ["%s_%s %s" % (way, n, SHAPE[n]) for n in FEW if not (whole and n in ("s-early", "s-late"))]
    if os.environ.get("HAND_BRIEF"):
        brief = BRIEF if os.environ["HAND_BRIEF"] == "1" else set(os.environ["HAND_BRIEF"].split(","))
        cases = {n for n in brief if "-" in n} or BRIEF_CASES
        way = lambda l: l.split()[1] if l.startswith("route ") else l.split("_")[0]
        say = [l for l in say if way(l) in brief and (l.startswith("route ") or l.split()[0].split("_", 1)[1] in cases)]
    return say + ["refused " + n for n in refused()]


def make(folder):
    y = np.zeros((H, W), dtype=np.uint16)
    cb = np.full((H // 2, W // 2), 512, dtype=np.uint16)
    cr = cb.copy()
    y[:RAMP] = 64 + np.arange(W) * 877 // W
    rng = np.random.default_rng(20261222)
    rows, cols = (H - RAMP) // BLOCK, W // BLOCK
    rgb = rng.uniform(0, 1, (rows, cols, 3)) * 0.92
    # (a third of them near grey, where the eye is most demanding; a third dark)
    soft = rng.uniform(0, 1, (rows, cols, 1)) < 0.33
    rgb = np.where(soft, rgb.mean(-1, keepdims=True) + (rgb - rgb.mean(-1, keepdims=True)) * 0.12, rgb)
    rgb = np.where(rng.uniform(0, 1, (rows, cols, 1)) < 0.33, rgb * 0.45, rgb)
    k = np.array([0.2627, 0.6780, 0.0593])
    luma = rgb @ k
    big = lambda v: np.repeat(np.repeat(v, BLOCK, 0), BLOCK, 1)
    small = lambda v: np.repeat(np.repeat(v, BLOCK // 2, 0), BLOCK // 2, 1)
    y[RAMP:] = big(np.round(64 + 876 * luma))
    cb[RAMP // 2:] = small(np.round(512 + 896 * (rgb[..., 2] - luma) / 1.8814))
    cr[RAMP // 2:] = small(np.round(512 + 896 * (rgb[..., 0] - luma) / 1.4746))
    with open(os.path.join(folder, "chart.yuv"), "wb") as f:
        for p in (y, cb, cr):
            p.tofile(f)
    for name, (text, _) in clf_files().items():
        open(os.path.join(folder, name), "w").write(text)
    for name, text in refused().items():
        open(os.path.join(folder, name), "w").write(text)
    x = np.linspace(0, 1, 1024)
    table = np.column_stack([x, curve_cal(x)])
    open(os.path.join(folder, "greys.cal"), "w").write(
        'CAL\n\nDESCRIPTOR "hand_check.py"\nDEVICE_CLASS "DISPLAY"\nCOLOR_REP "RGB"\n\nNUMBER_OF_FIELDS 4\nBEGIN_DATA_FORMAT\n'
        "RGB_I RGB_R RGB_G RGB_B\nEND_DATA_FORMAT\n\nNUMBER_OF_SETS 1024\nBEGIN_DATA\n" +
        "\n".join(number(r) for r in table) + "\nEND_DATA\n")
    open(os.path.join(folder, "list"), "w").write("\n".join(case_list()) + "\n")


# ----------------------------------------------------------------------------------------------- the check
def values(text):
    k = {}
    for kv in text.split():
        a, b = kv.split("=")
        k[a] = b if a in ("file", "greys", "own", "over", "fixed") else float(b)
    return k


FINE_KEYS = {"black", "white", "gamma", "red", "green", "blue", "redlow", "greenlow", "bluelow", "temperature", "tint"}
SHAPE_KEYS = {"filmblack", "start", "shoulder", "midtones", "shadows", "over", "fixed", "madefor"}


def check(folder, out, logpath):
    log = open(logpath, errors="replace").read()
    failed = 0
    worst = {}

    def say(ok, what):
        nonlocal failed
        print(("ok:   " if ok else "FAIL: ") + what)
        failed += not ok

    ways = {w.name: w for w in (Way(l) for l in log.splitlines() if l.startswith("route "))}
    files = {n: f for n, (_, f) in clf_files().items()}
    files["greys.cal"] = lambda c: at_curve(curve_cal(np.linspace(0, 1, 1024)), c)
    rows = np.arange(0, H, STRIDE)
    cols = np.arange(0, W, STRIDE)
    # (the pixels that chroma of the block at their side reaches are left out: the picture with nothing set has them as well)
    ramp_x = (cols * 877 // W) / 876.0
    load = lambda n: np.fromfile(os.path.join(out, n + ".f32"), dtype=np.float32).reshape(len(rows), len(cols), 3).astype(np.float64)
    ramp = rows < RAMP - 8
    way, off = None, None
    for line in case_list():
        name, _, rest = line.partition(" ")
        if name == "refused":
            m = re.search(r"^parse %s: refused: (.+)$" % re.escape(rest), log, re.M)
            say(m is not None and len(m.group(1)) > 10, "%s refused (%s)" % (rest, m.group(1) if m else "it was not"))
            continue
        if name == "route":
            way, off = ways.get(rest), None
            if way and os.path.exists(os.path.join(out, rest + "-off.f32")):
                off = load(rest + "-off")
            else:
                say(False, "%s: no picture" % rest)
            continue
        if off is None or not os.path.exists(os.path.join(out, name + ".f32")):
            say(False, "%s: no picture" % name)
            continue
        got, k = load(name), values(rest)
        if not SHAPE_KEYS & set(k) and "colour" not in k and "own" not in k:
            # --- the steps: worked out from the picture with nothing set
            want = off
            if set(k) - FINE_KEYS - {"file", "greys"}:
                want = colour(way, want, k)
            if FINE_KEYS & set(k):
                want = fine(way, want, k)
            for part in ("file", "greys"):
                if part in k:
                    want = files[k[part]](np.clip(want, 0, 1))
            d = way.delta(got, want)
            moved = way.delta(want, off).mean()
            greys = np.abs(got[ramp] - got[ramp].mean(-1, keepdims=True)).max()
            # (a colour's own steps leave the greys as they are)
            plain = "c-" not in name or greys < 2e-4
            kind = ("PQ " if way.pq else "SDR ") + ("files" if "file-" in name else "chain" if "file" in k else name.split("_")[1].split("-")[0])
            worst[kind] = max(worst.get(kind, (0, 0)), (d.max(), d.mean()))
            say(d.max() < 0.5 and d.mean() < 0.05 and moved > 0.05 and plain,
                "%s (%s): Delta E ITP %.4f on average, %.3f at the worst (99.99 %%: %.3f); it moves the picture by %.2f%s"
                % (name, rest[:70], d.mean(), d.max(), np.percentile(d, 99.99), moved, "" if plain else "; THE GREYS TAKE COLOUR"))
            continue
        x, base, line_ = ramp_x, off[ramp].mean(0).mean(-1), got[ramp].mean(0).mean(-1)
        if "colour" in k:
            # --- how much of their colour the highlights that are compressed keep
            def chroma(p):
                v = itp(way.light(p[~ramp]), way.container)
                return np.hypot(v[..., 1], v[..., 2])
            light = way.light(off[~ramp]).max(-1)
            bright = light > 0.6 * way.peak
            change = (chroma(got) - chroma(off))[bright].mean() * 720
            dark = np.abs(chroma(got) - chroma(off))[light < 0.02 * way.peak].mean() * 720
            say((change > 0.5) if k["colour"] > 0 else (change < -0.5) and dark < 0.2,
                "%s: the colour of the highlights moves by %+.2f (Delta E ITP) on average, that of the shadows by %.3f" % (name, change, dark))
            continue
        if "own" in k:
            # --- no colour outside of the display's own
            xy = [float(v) for v in k["own"].split(",")]
            m = np.linalg.inv(rgb_xyz(xy)) @ rgb_xyz(way.container)

            def outside(p):
                rgb = way.light(p[~ramp]) @ m.T
                return np.maximum(-rgb.min(-1), 0) / np.maximum(rgb.max(-1), 0.02 * way.peak)
            a, b = outside(off), outside(got)
            say((b > 0.03).mean() < 0.001 and (a > 0.03).mean() > 0.01,
                "%s: the colours outside of what the display shows by more than 3 %%: %.2f %% of the picture, %.3f %% with its own colours set"
                % (name, 100 * (a > 0.03).mean(), 100 * (b > 0.03).mean()))
            continue
        # --- the curve by hand, along the greys
        rises = np.diff(line_)
        peak = float(way.signal(np.array(way.peak)))
        fits = way.name in ("big", "equal", "top", "expand", "hlg")
        say(rises.min() > -2e-5 and line_.max() < peak + 1e-4 and np.abs(line_ - base).max() > 0.003,
            "%s (%s): it always rises (the least step %.2g), up to %.5f of %.5f, and moves the greys by up to %.4f"
            % (name, rest[:60], rises.min(), line_.max(), peak, np.abs(line_ - base).max()))
        if way.name in ("target", "hlgsdr", "expand", "black", "plus"):
            continue  # (what comes in, or the peak it goes into, is not known here, or the black is lifted after)
        source = min(way.source, 10000.0) or way.peak
        # (a picture that is raised goes up to the display's peak or its own, the lesser: libplacebo's target_gain)
        into = float(pq_of((min(way.peak, source) if way.gain > 1 else way.peak) / way.gain))
        most = float(pq_of(source))
        own = pq_of(way.light(base) / way.gain)
        if way.name == "hlg":
            x, most = own, into
        most = max(most, into)
        curve = lambda v: np.interp(v, x, own)
        if fits:
            curve = lambda v: np.minimum(v, into)
        want = shape(k, np.minimum(x, 1.0 if "fixed" in k else most), curve, most if not fits else into, into)
        if "fixed" in k:
            want = shape(k, x, curve, 1.0, float(pq_of(way.peak)))
            d = 720 * np.abs(pq_of(way.light(line_)) - want)
        else:
            d = 720 * np.abs(pq_of(way.light(line_) / way.gain) - want)
        worst["curve"] = max(worst.get("curve", (0, 0)), (d.max(), d.mean()))
        say(d.max() < 1.0 and d.mean() < 0.15, "%s: Delta E ITP %.4f on average, %.3f at the worst, from its arithmetic" % (name, d.mean(), d.max()))
    print("worst: " + "; ".join("%s %.3f (mean %.4f)" % (n, a, b) for n, (a, b) in sorted(worst.items())))
    print("HAND-CHECK %s: %d failed" % ("PASSED" if not failed else "FAILED", failed))
    return 0 if not failed else 1


if __name__ == "__main__":
    if len(sys.argv) == 3 and sys.argv[1] == "make":
        make(sys.argv[2])
    elif len(sys.argv) == 5 and sys.argv[1] == "check":
        sys.exit(check(sys.argv[2], sys.argv[3], sys.argv[4]))
    else:
        sys.exit(__doc__ or "usage: hand_check.py make <folder> | check <folder> <out> <log>")
