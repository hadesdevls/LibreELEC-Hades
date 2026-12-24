# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# By how much the readings of a meter are better when it is told what kind of display it looks at: displays of each kind,
# none of them the one of sources/spectra.c (the tops of their lobes some nanometres away, wider or narrower, the filters
# too), and meters whose filters are more or less those of the eye, through the program itself.
# And that one that is told the wrong kind is never far from what it would read untold. Of the two that are told: the
# i1Display, which has three sensors, and the Spyder 5 (and the 4, which is the same but for how it is written in its
# memory), with seven.
# Usage: lights_check.py HADES-METER SOURCES [HOW-MANY]
import math
import os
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
table = eval(table.strip().rstrip(';').replace('{', '(').replace('}', ')'), {'true': True, 'false': False})  # numbers, commas and braces
table = table if len(table) == len(names) else table[0]


def off(narrow):
    """a display of the same kind: LEDs, dots and emitters come some nanometres away; a line of a phosphor does not"""
    return 0.0 if narrow else r.uniform(-5, 5)


def display(name):
    lobes, filters, _ = table[names.index(name)]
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


def i1display(screen):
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


def spyder(screen):
    """seven filters, each of them anywhere near where it should be, and more or less wide"""
    one = METERS['spyder5'](screen)
    seven = []
    for top in (430, 460, 500, 540, 580, 620, 650):
        high, leaks = r.uniform(.5, 1.0), r.uniform(0.0, .02)
        seven.append([high * v + leaks for v in physics.lobe(top + r.uniform(-12, 12), r.uniform(35, 110))])
    one.sensors = [physics.mix((40.0, v)) for v in physics.filtered(seven)]
    one.memory = one.made()
    return one


def xy(v):
    return v[0] / sum(v), v[1] / sum(v)


refused = []  # a colour that there is not, as it was told of another kind of display


def error(p, screen, how):
    out = []
    for rgb in ((1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1)):
        screen.display.rgb = rgb
        true, got = physics.xyz(screen.display.light()), p.xyz()
        if got == 'error impossible' and how == 'wrong':
            refused.append(rgb)
            continue
        if isinstance(got, str):
            sys.exit('told %s, it does not read %s: %s' % (how, rgb, got))
        (x, y), (u, v) = xy(true), xy(got)
        out.append((math.hypot(x - u, y - v), abs(got[1] / true[1] - 1)))
    return out


mean = lambda a, i: sum(v[i] for v in a) / len(a)
print('  what is wrong in the readings of white, red, green and blue: (x, y) and Y, on average and the worst')
says = lambda a: '%.4f %.4f  %4.1f%% %5.1f%%' % (mean(a, 0), max(v[0] for v in a), 100 * mean(a, 1), 100 * max(v[1] for v in a))
for what, make in (('i1Display', i1display), ('Spyder', spyder))[int(os.environ.get('ONLY', 0)):]:
    all_of = {'any': [], 'told': [], 'wrong': []}
    for name in names:
        this = {'any': [], 'told': [], 'wrong': []}
        for _ in range(many):
            screen = Screen(display(name))
            p = Program(path, make(screen))
            if not p.ask('open').startswith('ok '):
                sys.exit('the program does not take it')
            kinds = {word: number for number, word, _ in p.types()[0]}
            for how, kind in (('any', 'any'), ('told', name), ('wrong', r.choice([n for n in names if n != name]))):
                if p.ask('type %s' % kinds[kind]) != 'ok':
                    sys.exit('the program does not know ' + kind)
                this[how] += error(p, screen, how)
            p.close()
        print('  %-9s %-15s untold %s   told %s   told another %s' % (what, name, says(this['any']), says(this['told']), says(this['wrong'])))
        for how in this:
            all_of[how] += this[how]
        check('%s, %s: told, it is better, and never far off' % (what, name), mean(this['told'], 0) < mean(this['any'], 0) and
              max(v[0] for v in this['told']) < .02)
    print('  %-9s all: untold %s   told %s   told another %s' % (what, *(says(all_of[how]) for how in ('any', 'told', 'wrong'))))
    check('%s: told, it is wrong by less than half' % what, mean(all_of['told'], 0) < .5 * mean(all_of['any'], 0) and
          mean(all_of['told'], 1) < .5 * mean(all_of['any'], 1) and mean(all_of['told'], 0) < .003)
    check('%s: told another, not by much more than untold' % what, mean(all_of['wrong'], 0) < 2.5 * mean(all_of['any'], 0) and
          mean(all_of['wrong'], 1) < .05 and len(refused) < len(all_of['wrong']) / 50)
    print('  (%d of those that were told another were refused as none that there is)' % len(refused))
    refused.clear()
check.end()
