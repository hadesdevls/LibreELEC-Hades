# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# By how much the readings of a meter are better when it is told what kind of display it looks at: displays of each kind,
# none of them the one of sources/spectra.c (the tops of their lobes some nanometres away, wider or narrower, the filters
# too), and meters whose filters are more or less those of the eye, through the program itself.
# Usage: lights_check.py HADES-METER SOURCES [HOW-MANY]
import math
import random
import re
import sys

import physics
from bench import Checks, Program, Screen
from fake_meters import METERS, I1d3

path, sources, many = sys.argv[1], sys.argv[2], int(sys.argv[3]) if len(sys.argv) > 3 else 12
physics.use_table(sources + '/observer.h')
check = Checks()
r = random.Random(20261222)

# the program's own lights, to start from
text = open(sources + '/spectra.c', encoding='utf-8').read()
KSF = re.search(r'#define KSF_RED (.*)', text).group(1)
names = re.findall(r'\{"([\w-]+)", "', text)
table = text[text.index('LIGHTS[] = {\n    {{{'):text.index('_Static_assert')].split('=', 1)[1].replace('KSF_RED', KSF)
table = eval(table.strip().rstrip(';').replace('{', '(').replace('}', ')'))  # nothing but numbers, commas and braces
table = table if len(table) == len(names) else table[0]


def off(narrow):
    """a display of the same kind: LEDs, dots and emitters come some nanometres away; a line of a phosphor does not"""
    return 0.0 if narrow else r.uniform(-5, 5)


def display(name):
    lobes, filters = table[names.index(name)]
    line = name in ('laser', 'laser-phosphor')
    out = []
    for top, left, right, height in lobes:
        narrow = left < 10
        wide = 1.0 if narrow else r.uniform(.8, 1.25)
        away = r.uniform(-4, 4) if line and narrow else off(narrow)
        out.append((top + away, left * wide, right * wide, height * r.uniform(.8, 1.25)))
    shift = [(r.uniform(-4, 4), r.uniform(-4, 4)) for _ in filters]
    primaries = []
    for (opens, opening, closes, closing, leaks), (a, b) in zip(filters, shift):
        one = []
        for nm in physics.NM:
            v = sum(h * 2.0 ** (-4.0 * ((nm - t) / (l if nm < t else w)) ** 2) for t, l, w, h in out)
            f = 1.0
            if opens:
                f /= 1.0 + math.exp((opens + a - nm) / opening)
            if closes:
                f /= 1.0 + math.exp((nm - closes - b) / closing)
            one.append(v * (leaks + (1.0 - leaks) * f))
        primaries.append(one)
    physics.DISPLAYS['this'] = tuple(primaries)
    return physics.Display('this', peak=100.0)


def meter(screen):
    """one whose filters are between those of the eye and wide ones"""
    how = r.uniform(.3, 1.0)
    one = METERS['i1d3-b'](screen)
    one.sensors = []
    for mine, eye in zip(physics.SENSORS, physics.CIE):
        by = r.randrange(-3, 4)
        moved = [mine[min(max(i - by, 0), 400)] for i in range(401)]
        one.sensors.append([90000.0 * (how * m + (1 - how) * e) for m, e in zip(moved, eye)][:351] + [0.0] * 50)
    one.internal, one.external = one.memory()
    return one


def xy(v):
    return v[0] / sum(v), v[1] / sum(v)


print('  what is wrong in the readings of white, red, green and blue: (x, y) and Y, on average and the worst')
all_before, all_after = [], []
for name in names:
    told, untold = [], []
    for _ in range(many):
        screen = Screen(display(name))
        p = Program(path, meter(screen))
        p.ask('open')
        kinds = {word: number for number, word, _ in p.types()[0]}
        for kind, into in (('any', untold), (name, told)):
            if p.ask('type %s' % kinds[kind]) != 'ok':
                sys.exit('the program does not know ' + kind)
            for rgb in ((1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1)):
                screen.display.rgb = rgb
                true, got = physics.xyz(screen.display.light()), p.xyz()
                (x, y), (u, v) = xy(true), xy(got)
                into.append((math.hypot(x - u, y - v), abs(got[1] / true[1] - 1)))
        p.close()
    mean = lambda a, i: sum(v[i] for v in a) / len(a)
    print('  %-15s untold %.4f %.4f  %4.1f%% %4.1f%%   told %.4f %.4f  %4.1f%% %4.1f%%' % (
        name, mean(untold, 0), max(v[0] for v in untold), 100 * mean(untold, 1), 100 * max(v[1] for v in untold),
        mean(told, 0), max(v[0] for v in told), 100 * mean(told, 1), 100 * max(v[1] for v in told)))
    all_before += untold
    all_after += told
    check('%s: told, it is better, and never far off' % name, mean(told, 0) < mean(untold, 0) and mean(told, 1) < mean(untold, 1) and
          max(v[0] for v in told) < .02)
print('  all: untold %.4f %.1f%%, told %.4f %.1f%%' % (mean(all_before, 0), 100 * mean(all_before, 1), mean(all_after, 0),
                                                       100 * mean(all_after, 1)))
check('told, it is wrong by less than half', mean(all_after, 0) < .5 * mean(all_before, 0) and mean(all_after, 1) < .5 * mean(all_before, 1))
check.end()
