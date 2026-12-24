# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# The files of corrections: a good one makes the readings right, and any other is refused with its reason and leaves the
# meter as it was. Usage: corrections_test.py HADES-METER SOURCES [FOLDER-FOR-SAMPLES]
import os
import struct
import sys

import physics
from bench import Checks, Program, Screen
from fake_meters import METERS

path = sys.argv[1]
check = Checks()
away = physics.use_table(sys.argv[2] + '/observer.h')
check('the table of the observer is the one that there is a formula of', away < 0.06, away)


def ccss(spectra, first=380, last=780, step=1, words='', name='SPEC_%03d', table=None, sets=None, bands=None, norm='1.000000'):
    nm = [first + i * step for i in range(int(round((last - first) / step)) + 1)]
    names = ['SAMPLE_ID'] + [name % int(n + 0.5) for n in nm]
    at = lambda s, n: s[int(n) - 380] + (n - int(n)) * (s[min(int(n) - 379, 400)] - s[int(n) - 380])
    rows = table if table is not None else ['%d ' % (k + 1) + ' '.join('%.6g' % at(s, n) for n in nm) for k, s in enumerate(spectra)]
    return ('CCSS   \n\nDESCRIPTOR "Not one of a real display"\nORIGINATOR "Hades \'test\'"\nCREATED "Tue Dec 22 21:00:00 2026"\n'
            'KEYWORD "DISPLAY"\nDISPLAY "A display"\nKEYWORD "TECHNOLOGY"\nTECHNOLOGY "Unknown"\n%s'
            'KEYWORD "SPECTRAL_BANDS"\nSPECTRAL_BANDS "%s"\nSPECTRAL_START_NM "%f"\nSPECTRAL_END_NM "%f"\nSPECTRAL_NORM "%s"\n'
            '\n# a comment, "with a quote\nNUMBER_OF_FIELDS %d\nBEGIN_DATA_FORMAT\n%s \nEND_DATA_FORMAT\n\nNUMBER_OF_SETS %s\n'
            'BEGIN_DATA\n%s\nEND_DATA\n' % (words, bands or len(nm), first, last, norm, len(names), ' '.join(names),
                                            sets or len(rows), ' \n'.join(rows))).encode()


def ccmx(matrix, instrument='X-Rite i1 DisplayPro, ColorMunki Display', base=1, words='', rep='XYZ'):
    return ('CCMX\n\nDESCRIPTOR "Not one of a real display"\nINSTRUMENT "%s"\nDISPLAY "Another \xe9 display"\n%s'
            'KEYWORD "DISPLAY_TYPE_REFRESH"\nDISPLAY_TYPE_REFRESH "NO"\n%sKEYWORD "COLOR_REP"\nCOLOR_REP "%s"\n\n'
            'NUMBER_OF_FIELDS 3\nBEGIN_DATA_FORMAT\nXYZ_X XYZ_Y XYZ_Z \nEND_DATA_FORMAT\n\nNUMBER_OF_SETS 3\nBEGIN_DATA\n%s\n'
            'END_DATA\n' % (instrument, words, 'DISPLAY_TYPE_BASE_ID "%d"\n' % base if base else '', rep,
                            '\n'.join(' '.join('%.6f' % v for v in row) for row in matrix))).encode('latin-1')


def edr(spectra, first=380.0, last=780.0, step=1.0, factors=None, sets=None, kind=1, bands=None):
    head = bytearray(600)
    head[0:9] = b'EDR DATA1'
    struct.pack_into('<Q', head, 0x18, 1300000000)
    head[0x60:0x60 + 14] = b'A display, EDR'
    struct.pack_into('<ii', head, 0x160, 1, sets if sets is not None else len(spectra))
    struct.pack_into('<h', head, 0x22e, kind)
    struct.pack_into('<3d', head, 0x230, first, last, step)
    out = bytes(head)
    for s in spectra:
        values = [s[int(first + i * step) - 380] / 1000.0 for i in range(int(round((last - first) / step)) + 1)]
        out += b'DISPLAY DATA'.ljust(128, b'\0') + b'SPECTRAL DATA'.ljust(16, b'\0')
        out += struct.pack('<iii', bands or len(values), 0, 0) + struct.pack('<%dd' % len(values), *values)
    if factors:
        out += b'CORRECTION DATA'.ljust(0x50, b'\0') + struct.pack('<iii', len(factors), 0, 0)
        out += struct.pack('<%dd' % len(factors), *factors)
    return out


def give(p, data):
    return p.ask('correction %d' % len(data), data)


def wrong(p, screen):
    """the worst of its readings of a few colours, over their Y"""
    worst = 0.0
    for rgb in ((1, 1, 1), (1, .1, .1), (.1, 1, .1), (.1, .1, 1)):
        screen.display.rgb = rgb
        true, got = physics.xyz(screen.display.light()), p.xyz()
        worst = max(worst, max(abs(g - t) for g, t in zip(got, true)) / true[1])
    return worst


# ---- a display with lasers, that a meter with wide filters sees worst
screen = Screen(physics.Display('laser', peak=100.0))
laser = screen.display.primaries
p = Program(path, METERS['i1d3-b'](screen))
p.ask('open')
before = wrong(p, screen)
factors = [1.0 + (i % 7) / 10.0 for i in range(401)]
GOOD = {
    'ccss, every nm': ccss(laser),
    'ccss, every nm, with words that nobody reads': ccss(laser, words='UI_SELECTORS "z"\nREFERENCE "x"\nDISPLAY_TYPE_REFRESH "NO"\n'),
    'ccss, with the ends of lines of Windows': ccss(laser).replace(b'\n', b'\r\n'),
    'ccss, whose scale is not one': ccss([[v * 50.0 for v in s] for s in laser], norm='50.0'),
    'ccss, with its white too': ccss(laser + [physics.mix(*((1.0, s) for s in laser))]),
    'edr': edr(laser),
    'edr, with factors for each nm': edr([[v / f for v, f in zip(s, factors)] for s in laser], factors=factors),
}
check('without a correction it is wrong', before > 0.05, before)
for what, data in GOOD.items():
    p.ask('type 0')
    check('%s: before it, wrong again' % what, abs(wrong(p, screen) - before) < 1e-3)
    answer = give(p, data)
    check('%s: is taken' % what, answer == ('ok spectra A display, EDR' if what.startswith('edr') else 'ok spectra A display'), answer)
    now = wrong(p, screen)
    check('%s: and the readings are right' % what, now < 0.002, now)

# ---- refused, with the reason, and it stays as it was
cut = ccss(laser)
row = lambda s: ' '.join('%.6g' % v for v in s)
flat = [1.0] * 401
BAD = {
    'nothing that it knows': (b'hello', 'it is neither a .ccss, a .ccmx nor an .edr'),
    'a picture': (b'\x89PNG\r\n\x1a\n' + bytes(5000), 'it is neither a .ccss, a .ccmx nor an .edr'),
    'a page': (b'<!doctype html><title>x</title>', 'it is neither a .ccss, a .ccmx nor an .edr'),
    'only its first word': (b'CCSS\n', 'it ends before its values'),
    'blanks': (b' \n \n', 'it is empty'),
    'half of it': (cut[:len(cut) // 2], 'it has fewer values than it says'),
    'all but its last word': (cut[:-10], 'it has more values than it says'),
    'two of its tables': (cut + cut, 'it has more than one table'),
    'two spectra': (ccss(laser[:2]), 'it has fewer than three spectra'),
    'more spectra than it has': (ccss(laser, sets=4), 'it has fewer values than it says'),
    'fewer spectra than it has': (ccss(laser + laser[:1], sets=3), 'it has more values than it says'),
    'a hundred and one': (ccss(laser, sets=101), 'it has too many spectra'),
    'spectra by half': (ccss(laser, sets='3.5'), 'it has too many spectra'),
    'bands enough for a book': (ccss(laser, bands=100000), 'it has too many bands'),
    'less than no bands': (ccss(laser, bands=-4), 'it has too many bands'),
    'more bands than it has': (ccss(laser, bands=402), 'one of its fields is missing'),
    'its bands from 500 nm': (ccss(laser, first=500), 'its spectra do not go from 420 to 700 nm'),
    'its bands to 600 nm': (ccss(laser, last=600), 'its spectra do not go from 420 to 700 nm'),
    'its bands backwards': (cut.replace(b'START_NM "380', b'START_NM "980'), 'it does not say which wavelengths it has'),
    'a scale of nothing': (ccss(laser, norm='0.0'), 'its scale is not one'),
    'a value that is not a number': (cut.replace(b'BEGIN_DATA\n1 ', b'BEGIN_DATA\n1 nan ', 1), 'one of its values is not a number'),
    'a value that is a name': (cut.replace(b'BEGIN_DATA\n1 ', b'BEGIN_DATA\n1 0x10 ', 1), 'one of its values is not a number'),
    'a value of forty digits': (cut.replace(b'BEGIN_DATA\n1 ', b'BEGIN_DATA\n1 ' + b'9' * 45 + b' ', 1), 'one of its values is not a number'),
    'three times the same colour': (ccss([laser[0]] * 3), 'its spectra are not those of three colours'),
    'three greys': (ccss([flat, [2.0] * 401, [3.0] * 401]), 'its spectra are not those of three colours'),
    'light less than nothing': (ccss([[-v for v in s] for s in laser]), 'one of its spectra is not light'),
    'a dark one': (ccss([laser[0], laser[1], [0.0] * 401]), 'one of its spectra is not light'),
    'a quote that does not close': (b'CCSS\nDISPLAY "x\n', 'it is not written as such a file is'),
    'a word alone in its line': (b'CCSS\nDISPLAY\nORIGINATOR "x"\n', 'it is not written as such a file is'),
    'a field twice': (cut.replace(b'SAMPLE_ID', b'SPEC_400', 1), 'it has a field twice'),
    'a table without its fields': (b'CCSS\nBEGIN_DATA\n1 2 3\nEND_DATA\n', 'it does not say what its values are'),
    'fields before their number': (b'CCSS\nBEGIN_DATA_FORMAT\nX\nEND_DATA_FORMAT\n', 'it does not say how many fields it has'),
    'a matrix of another meter': (ccmx([[1, 0, 0], [0, 1, 0], [0, 0, 1]], 'Datacolor SpyderX'), 'it was made for another meter'),
    'a matrix over a kind that it has not got': (ccmx([[1, 0, 0], [0, 1, 0], [0, 0, 1]], base=77),
                                                  'it was made over a kind of display that this meter has not got'),
    'a matrix of nothing': (ccmx([[0, 0, 0]] * 3), 'its matrix is not that of a correction'),
    'a matrix upside down': (ccmx([[0, 0, 1], [0, 1, 0], [1, 0, 0]]), 'its matrix is not that of a correction'),
    'a matrix three times too large': (ccmx([[3, 0, 0], [0, 3, 0], [0, 0, 3]]), 'its matrix is not that of a correction'),
    'a matrix of Lab': (ccmx([[1, 0, 0], [0, 1, 0], [0, 0, 1]], rep='LAB'), 'it is not a matrix of XYZ'),
    'edr, cut': (edr(laser)[:700], 'it is cut short'),
    'edr, its head cut': (edr(laser)[:599], 'it is cut short'),
    'edr, its factors cut': (edr(laser, factors=factors)[:-8], 'it is not written as such a file is'),
    'edr, a million spectra': (edr(laser, sets=1000000), 'it has fewer than three spectra, or too many'),
    'edr, less than no spectra': (edr(laser, sets=-3), 'it has fewer than three spectra, or too many'),
    'edr, more spectra than it has': (edr(laser, sets=50), 'it is cut short'),
    'edr, steps of nothing': (edr(laser)[:0x240] + bytes(8) + edr(laser)[0x248:], 'it does not say which wavelengths it has'),
    'edr, bands enough for a book': (edr(laser)[:0x240] + struct.pack('<d', 0.5) + edr(laser)[0x248:], 'it has too many bands'),
    'edr, other bands inside': (edr(laser, bands=400), 'it is not written as such a file is'),
    'edr, without spectra': (edr(laser, kind=0), 'it has no spectra'),
    'edr, a value that is not a number': (edr([[float('nan')] + s[1:] for s in laser]), 'one of its values is not a number'),
}
give(p, GOOD['ccss, every nm'])
for what, (data, why) in BAD.items():
    answer = give(p, data)
    check('%s: refused' % what, answer == 'error file ' + why, answer)
p.ask('type 1')
one = wrong(p, screen)
give(p, BAD['a dark one'][0])
give(p, BAD['a matrix of another meter'][0])
check('and it reads as before them', abs(wrong(p, screen) - one) < 1e-3)
code, text = p.close()
check('nothing of it was a fault of the program', code == 0 and text == '', text[-2000:])

# ---- spectra in bands of 3.33 nm, as a spectrometer has them, of a display that is not of lines
screen = Screen(physics.Display('oled', peak=100.0))
p = Program(path, METERS['i1d3-b'](screen))
p.ask('open')
answer = give(p, ccss(screen.display.primaries, first=380, last=730, step=10.0 / 3.0))
now = wrong(p, screen)
check('ccss of every 3.33 nm', answer == 'ok spectra A display' and now < 0.002, (answer, now))
answer = give(p, ccss(screen.display.primaries, first=380, last=730, step=10))
now = wrong(p, screen)
check('ccss of every 10 nm', answer == 'ok spectra A display' and now < 0.004, (answer, now))
p.close()

# ---- a matrix, for each meter: from what it says to what is right
NAMES = {'i1d3-b': ('X-Rite i1 DisplayPro, ColorMunki Display', 1), 'spyderx': ('Datacolor SpyderX', None),
         'spyder3': ('Datacolor Spyder3', 1), 'spyder4': ('Datacolor Spyder4', 1), 'spyder5': ('Datacolor Spyder5', 1),
         'spyderx2': ('Datacolor SpyderX2', None), 'spyder2024': ('Datacolor Spyder 2024', None),
         'colorhug': ('Hughski ColorHug', None), 'colorhug2': ('Hughski ColorHug2', None)}
for name, (instrument, base) in NAMES.items():
    screen = Screen(physics.Display('laser', peak=100.0))
    p = Program(path, METERS[name](screen))
    p.ask('open')
    if name == 'spyderx':
        screen.covered = True
        p.ask('black')
        screen.covered = False
    if name in ('spyder4', 'spyder5'):  # (its matrices are over what it reads by a flat spectrum, which is no kind of display)
        check('%s: a matrix that changes nothing' % name, give(p, ccmx([[1, 0, 0], [0, 1, 0], [0, 0, 1]], instrument, base)) ==
              'ok matrix Another display')
    before = wrong(p, screen)
    seen, true = [], []
    for rgb in ((1, 0, 0), (0, 1, 0), (0, 0, 1)):
        screen.display.rgb = rgb
        seen.append(p.xyz())
        true.append(physics.xyz(screen.display.light()))
    turn = lambda rows: [list(c) for c in zip(*rows)]
    m = physics.matrix(turn(true), physics.inverse(turn(seen)))
    for other, (theirs, _) in NAMES.items():
        if other != name:
            answer = give(p, ccmx(m, theirs, base))
            check('%s: a matrix of a %s is not for it' % (name, other), answer == 'error file it was made for another meter', answer)
    if name in ('spyder4', 'spyder5'):
        answer = give(p, ccss(screen.display.primaries))
        now = wrong(p, screen)
        check('%s: takes spectra' % name, answer == 'ok spectra A display' and now < 0.06 < before, (answer, now, before))
    elif name != 'i1d3-b':
        answer = give(p, ccss(screen.display.primaries))
        check('%s: takes no spectra' % name, answer.startswith('error file it has spectra, and this meter does not say'), answer)
    answer = give(p, ccmx(m, instrument, base))
    now = wrong(p, screen)
    check('%s: its matrix is taken' % name, answer == 'ok matrix Another display', answer)
    check('%s: and its readings are right' % name, now < 0.012 < before, (before, now))
    p.ask('type 0')
    after = wrong(p, screen)
    check('%s: until another kind is chosen' % name, now < after < 0.12 if name in ('spyder4', 'spyder5') else abs(after - before) < 0.01, after)
    code, text = p.close()
    check('%s: ends well' % name, code == 0 and text == '', text[-2000:])

# ---- some of them, for files_fuzz to change
if len(sys.argv) > 3:
    from fake_meters import ColorHug, I1d3, Spyder3, Spyder5, SpyderX
    samples = {'a.ccss': ccss(laser, first=380, last=730, step=10.0 / 3.0), 'b.ccmx': ccmx(m), 'c.edr': edr(laser, step=5.0),
               'd.edr': edr(laser, step=4.0, factors=factors)}
    for name, kind in (('e.usb', I1d3), ('f.usb', SpyderX), ('g.usb', ColorHug), ('h.usb', Spyder5), ('i.usb', Spyder3)):
        samples[name] = kind(screen).device() + kind(screen).config()
    os.makedirs(sys.argv[3], exist_ok=True)
    for name, data in samples.items():
        with open(sys.argv[3] + '/' + name, 'wb') as f:
            f.write(data)
check.end()
