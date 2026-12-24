# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The light that a fake meter looks at, and how its sensors see it: the truth that hades-meter's readings are compared
# with. Spectra are lists of a value for each nm from 380 to 780, in mW/m2/sr/nm.
#
# The observer is not the table that hades-meter has: it is the sum of lobes of Wyman, Sloan and Shirley, "Simple
# Analytic Approximations to the CIE XYZ Color Matching Functions", Journal of Computer Graphics Techniques 2(2), 2013
# (its table 1), which is within about 1 % of it. A mistake of a table or of a scale would not be in both.
import math
import re

NM = range(380, 781)
LUMENS = 0.683002  # lm/mW at 555 nm


def lobe(top, left, right=None):
    right = right or left
    return [2.0 ** (-4.0 * ((nm - top) / (left if nm < top else right)) ** 2) for nm in NM]


def wyman(terms):
    out = []
    for nm in NM:
        out.append(sum(a * math.exp(-0.5 * ((nm - m) * (l if nm < m else r)) ** 2) for a, m, l, r in terms))
    return out


CIE = [
    wyman(((0.362, 442.0, 0.0624, 0.0374), (1.056, 599.8, 0.0264, 0.0323), (-0.065, 501.1, 0.0490, 0.0382))),
    wyman(((0.821, 568.8, 0.0213, 0.0247), (0.286, 530.9, 0.0613, 0.0322))),
    wyman(((1.217, 437.0, 0.0845, 0.0278), (0.681, 459.0, 0.0385, 0.0725))),
]


def use_table(path):
    """From here on, the truth is the CIE's table (observer.h) and not that formula: where a line of a laser is, the
    formula is some hundredths away. How far it is from it anywhere, over its top."""
    text = open(path, encoding='ascii').read()
    values = [float(v) for v in re.findall(r'\d+(?:\.\d+)?(?:e-?\d+)?', text[text.index('= {'):])]
    assert len(values) == 3 * 471
    table = [values[c * 471 + 20:c * 471 + 20 + len(NM)] for c in range(3)]
    away = max(abs(a - b) for c in range(3) for a, b in zip(table[c], CIE[c]))
    CIE[:] = table
    return away


def mix(*parts):
    """mix((weight, spectrum), ...)"""
    return [sum(w * s[i] for w, s in parts) for i in range(len(NM))]


def through(sensor, light):
    return sum(a * b for a, b in zip(sensor, light))


def xyz(light):
    return [LUMENS * through(c, light) for c in CIE]


def scaled(light, y):
    """the same light, of y cd/m2"""
    return mix((y / xyz(light)[1], light))


# Displays as far from each other as they come: what makes red has five lines in one, is a hump in others and a single
# line in the one with lasers
_KSF = mix((.09, lobe(609, 2.5)), (.32, lobe(613.5, 2.5)), (.9, lobe(630.5, 2.5)), (.5, lobe(634.5, 2.5)),
           (.22, lobe(647.5, 2.5)))
DISPLAYS = {
    'lcd-wide': (_KSF, lobe(540, 52), lobe(449, 19)),
    'oled': (lobe(624, 36, 52), mix((1.0, lobe(533, 38, 44)), (0.25, lobe(556, 40))), lobe(460, 19, 28)),
    'laser': (lobe(638, 2), lobe(525, 2), lobe(465, 2)),
    'lcd': (mix((1.0, lobe(606, 38, 56)), (0.05, lobe(540, 50))), mix((1.0, lobe(544, 44)), (0.08, lobe(450, 19))),
            mix((1.0, lobe(450, 18, 24)), (0.04, lobe(530, 45)))),
    'qd-oled': (lobe(629, 25, 30), lobe(529, 27, 32), lobe(457, 14, 26)),
}


class Display:
    """what is on the screen, by its linear light: red, green and blue at 1 make white of peak cd/m2 and D65"""

    def __init__(self, kind='oled', peak=100.0, black=0.0):
        primaries = DISPLAYS[kind]
        m = [xyz(p) for p in primaries]  # m[c] is the XYZ of primary c
        white = [0.95047 * peak, peak, 1.08883 * peak]
        # solve sum(c) k[c]*m[c] = white
        k = solve([[m[c][i] for c in range(3)] for i in range(3)], white)
        self.primaries = [mix((k[c], primaries[c])) for c in range(3)]
        self.black = scaled(self.primaries[2], black) if black else mix((0.0, primaries[0]))
        self.rgb = (1.0, 1.0, 1.0)

    def light(self):
        return mix((1.0, self.black), *((v, p) for v, p in zip(self.rgb, self.primaries)))


def solve(a, b):
    """a x = b, 3 by 3"""
    def det(m):
        return (m[0][0] * (m[1][1] * m[2][2] - m[1][2] * m[2][1]) - m[0][1] * (m[1][0] * m[2][2] - m[1][2] * m[2][0]) +
                m[0][2] * (m[1][0] * m[2][1] - m[1][1] * m[2][0]))
    d = det(a)
    return [det([[b[r] if c == i else a[r][c] for c in range(3)] for r in range(3)]) / d for i in range(3)]


def inverse(a):
    columns = [solve(a, [1.0 if r == c else 0.0 for r in range(3)]) for c in range(3)]
    return [[columns[c][r] for c in range(3)] for r in range(3)]


def matrix(rows, columns):
    """rows by columns"""
    return [[sum(rows[r][k] * columns[k][c] for k in range(len(columns))) for c in range(len(columns[0]))]
            for r in range(len(rows))]


def filtered(sensors):
    """what is left of them by a filter for the infrared, and what silicon sees of each colour"""
    silicon = ((380, .25), (450, .45), (550, .72), (650, .95), (700, 1.0), (781, .95))
    out = []
    for s in sensors:
        one = []
        for nm, v in zip(NM, s):
            (a, low), (b, high) = [(p, q) for p, q in zip(silicon, silicon[1:]) if p[0] <= nm < q[0]][0]
            one.append(v * (low + (high - low) * (nm - a) / (b - a)) / (1.0 + math.exp((nm - 680.0) / 8.0)))
        out.append(one)
    return out


# Those of a meter with seven sensors: none of them is of X, Y or Z, and what makes them of all of them is worked out
SEVEN = filtered([lobe(434, 52), lobe(462, 44), lobe(503, 70), lobe(541, 88), lobe(577, 60), lobe(617, 74), lobe(652, 48)])

# The filters of a meter are not those of the eye: their tops are some nm away, they are wider, and red's has not all of
# the blue lobe of X. (tristimulus colorimeters: f1' of 3 to 10 %.)
SENSORS = [
    mix((1.02, lobe(602, 72, 62)), (0.24, lobe(446, 40, 44))),
    lobe(553, 92, 104),
    mix((1.7, lobe(449, 42, 56))),
]
