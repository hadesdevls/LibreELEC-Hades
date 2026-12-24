# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# hades-meter with every meter it knows: what it reads is the light that is there, and what goes wrong is said by its
# name. Usage: meters_test.py HADES-METER
import sys

import physics
from bench import Checks, Program, Screen
from fake_meters import METERS

path = sys.argv[1]
check = Checks()


def error_of(got, true):
    return max(abs(g - t) for g, t in zip(got, true)) / true[1]


OPEN = {
    'i1d3': 'ok model=i1d3 black=no ambient=1 lights=1 version=v1.03 name=i1Display Pro, ColorChecker Display',
    'i1d3-b': 'ok model=i1d3 black=no ambient=1 lights=1 version=v2.28 name=i1Display Pro, ColorChecker Display',
    'colormunki': 'ok model=colormunki black=no ambient=1 lights=1 version=v1.03 name=ColorMunki Display',
    'spyder3': 'ok model=spyder3 black=no ambient=0 lights=0 version=4.15 name=Spyder3',
    'spyder4': 'ok model=spyder4 black=no ambient=0 lights=1 version=7.6 name=Spyder4',
    'spyder5': 'ok model=spyder5 black=no ambient=0 lights=1 version=10.1 name=Spyder5',
    'spyderx': 'ok model=spyderx black=must ambient=1 lights=0 version=1.00 name=SpyderX',
    'spyderx2': 'ok model=spyderx2 black=may ambient=1 lights=0 version=2.00 name=SpyderX2',
    'spyder2024': 'ok model=spyder2024 black=no ambient=1 lights=0 version=2.00 name=Spyder, SpyderPro',
    'colorhug': 'ok model=colorhug black=no ambient=0 lights=0 version=1.2.5 name=ColorHug',
    'colorhug2': 'ok model=colorhug2 black=no ambient=0 lights=0 version=2.0.7 name=ColorHug2',
}
WORDS = {
    'i1d3': 'any lcd lcd-wide lcd-qd oled qd-oled laser laser-phosphor lamp',
    'spyder3': 'any',
    'spyderx': 'lcd-ccfl lcd lcd-wide lcd-gb',
    'spyderx2': 'lcd-ccfl lcd lcd-wide lcd-gb lcd-bright',
    'spyder2024': 'lcd-ccfl lcd lcd-wide lcd-gb lcd-bright oled mini-led',
    'colorhug': 'lcd-ccfl lamp lcd',
    'colorhug2': 'lcd-ccfl lamp lcd',
}

for name, make in METERS.items():
    # (a Spyder 3 reads as they are the displays that its maker had, and cannot be told of any other)
    screen = Screen(physics.Display('lcd' if name == 'spyder3' else 'oled', peak=120.0))
    meter = make(screen)
    p = Program(path, meter)
    if name not in OPEN:
        check('%s: takes the codes' % name, p.codes() == 'ok')
    opened = p.ask('open')
    if name in OPEN:
        check('%s: says who it is' % name, p.greeting == 'hades-meter 1' and opened == OPEN[name], (p.greeting, opened))
    else:
        check('%s: is opened with the fifth' % name, opened.startswith('ok model=i1d3 ') and meter.tries == 5, opened)
    kinds, chosen = p.types()
    words = [k[1] for k in kinds]
    want = WORDS.get(name, WORDS['i1d3'])
    check('%s: the kinds of display that it can be told' % name, sorted(words) == sorted(want.split()) and
          [k[0] for k in kinds] == [str(i) for i in range(len(kinds))], words)
    check('%s: one of them is chosen' % name, chosen.startswith('ok ') and int(chosen[3:]) < len(kinds), chosen)

    if 'black=must' in opened:
        check('%s: does not read before its black' % name, p.ask('read') == 'error black')
    if 'black=no' not in opened:
        check('%s: does not take a lit screen for black' % name, p.ask('black') == 'error light')
        if 'black=must' in opened:
            check('%s: nor reads after that' % name, p.ask('read') == 'error black')
        screen.covered = True
        check('%s: takes its black' % name, p.ask('black') == 'ok')
        dark = p.xyz()
        check('%s: then reads nothing with its opening covered' % name, max(abs(v) for v in dark) < 0.02, dark)
        screen.covered = False
    else:
        check('%s: has no black to take' % name, p.ask('black') == 'error unsupported')

    # the lights of the display that its maker had: every one of them, from 0.05 to 120 cd/m2
    if 'lights=1' in opened:
        check('%s: is told that it is an OLED' % name, p.ask('type %d' % words.index('oled')) == 'ok')
    worst, spread = 0.0, []
    for rgb in ((1, 1, 1), (1, 0, 0), (0, 1, 0), (0, 0, 1), (.2, .2, .2), (.02, .02, .02), (.004, .004, .004), (.5, .1, .02)):
        screen.display.rgb = rgb
        true, got = physics.xyz(screen.display.light()), p.xyz()
        # (each of its counts is of some hundredths of a cd/m2, as much as the smallest of these)
        wrong = 9.9 if isinstance(got, str) else max(abs(g - t) for g, t in zip(got, true)) / (true[1] + 2.0)
        worst = max(worst, wrong)
        spread.append('%s %.4f' % (rgb, wrong))
    # (the ones with seven sensors work out X, Y and Z of a display that they were not told of exactly: of a blue that is
    # as much as 0.3 % of its Z, which is ten times its Y)
    check('%s: reads the light that there is' % name, worst < (0.04 if name in ('spyder4', 'spyder5') else 0.02), spread)

    # and as any other kind of display, not far from it
    screen.display.rgb = (1, 1, 1)
    said, true = [], physics.xyz(screen.display.light())
    for i in list(range(len(kinds))) + [int(chosen[3:])]:
        answer = p.ask('type %d' % i)
        got = p.xyz()
        if name.startswith('colorhug') and words[i] == 'lamp' and got == 'error unsupported':
            continue  # (nobody wrote a matrix for projectors into it)
        said.append((words[i], answer, 9.9 if isinstance(got, str) else round(max(abs(g - t) for g, t in zip(got, true)) / true[1], 3)))
    check('%s: reads it as each kind of display' % name, all(a == 'ok' and w < 0.15 for _, a, w in said), said)

    screen.ambient, screen.room = True, 80.0
    lux = p.xyz('ambient')
    if 'ambient=1' in opened:
        good = isinstance(lux, list) and (abs(lux[0] - 80.0) < 1.0 if name.startswith('spyder') else lux[0] > 1.0)
        check('%s: reads the light of the room' % name, good, lux)
    else:
        check('%s: does not say that it can read the room' % name, lux == 'error unsupported', lux)
    if name.startswith(('i1d3', 'colormunki')):
        check('%s: with its cover on, does not read the screen' % name, p.ask('read') == 'error position')
    screen.ambient = False
    check('%s: and reads the screen again' % name, isinstance(p.xyz(), list))
    code, text = p.close()
    check('%s: ends with the connection' % name, code == 0 and text == '', (code, text[-3000:]))

# ---- what an i1Display counts in the dark is of each of its three sensors, and is not light
for name in ('i1d3', 'i1d3-b'):
    screen = Screen(physics.Display('oled', peak=120.0))
    screen.display.rgb = (0, 0, 0)
    meter = METERS[name](screen)
    meter.black = [2.0, 5.0, 3.0]
    meter.internal, meter.external = meter.memory()
    p = Program(path, meter)
    p.ask('open')
    dark = p.xyz()
    check('%s: reads nothing where there is nothing' % name, isinstance(dark, list) and max(abs(v) for v in dark) < 0.004, dark)
    p.close()

check.end()
