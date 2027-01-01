#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# screens_test.py <tree> <kit> <empty folder> <screens-test...>
#
# The screens before the interface (packages/sysutils/hades-picture) as a person sees them, drawn on the build host by
# screens-test (src/screens-test.c) with what make-kit.py made (<kit>: their texts, typefaces and code):
#  - every text that a script or a program of the start names is in the catalogs, and every text of the screens is used
#  - every screen in every language, with the longest names, on four sizes of display: no text is cut
#  - the light is where the progress says, and goes round where how much is left is not known
#  - the line of light of the eclipse is gone before the words that are beside it, at either side: over them it would be
#    as a line through what they say
#  - the code leads to the address of the recipe, read here by a decoder of its own, with a tenth of it hidden too; and
#    that address is a guide of this tree
#  - what an update says of its two versions, by the init itself: from one to the other, and nothing where they are not
#    known or have the same name
#  - the writing of the boot menu of a UEFI computer (menu.h): the pictures in English that the tree keeps are the ones
#    that the program draws, pixel by pixel (Pillow), and in no language is a text of it cut, on any screen of the theme
# Each check is made a second time on something spoiled, which must fail. Exit 0 when all of it is as it must be.
import math
import os
import random
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

TREE, KIT, WORK, PROGRAM = sys.argv[1], sys.argv[2], sys.argv[3], sys.argv[4:]
SIZES = ((1920, 1080), (1024, 768), (1280, 720), (3440, 1440))
# the texts that are of the screens alone (the rest are of the questions, in the settings too)
OWN = [*range(34715, 34800), *range(35000, 35150), *range(35202, 35211)]
INSTALLER = range(35000, 35150)  # (those of the installer: installer_screens_test.py draws its screens)
MENU = [34779, *range(34780, 34792), *range(34796, 34800)]  # (those of the boot menus, in their pictures: src/menu.c)
passed = failed = 0


def check(what, ok, more=''):
    global passed, failed
    passed, failed = passed + bool(ok), failed + (not ok)
    print(('ok   ' if ok else 'FAIL ') + what + (': ' + more if more else ''), flush=True)


def read(path):
    with open(os.path.join(TREE, path), encoding='utf-8') as f:
        return f.read()


# ---- which texts are named, and where

INIT = 'packages/sysutils/busybox/scripts/'
CRYPT = 'packages/sysutils/hades-crypt/scripts/hades-crypt'
NAMED = {
    # (the calls of the shell scripts: screen_line, screen_steps, and what a function of the init hands on to them)
    'sh': (INIT + 'init', INIT + 'fs-resize', 'packages/mediacenter/LibreELEC-settings/scripts/factory-reset',
           'packages/mediacenter/kodi/scripts/kodi-display-notice', 'packages/mediacenter/kodi/scripts/kodi-failed-notice',
           'packages/tools/installer/scripts/installer', 'packages/sysutils/hades-diag/scripts/output-check.sh'),
    'py': ('packages/mediacenter/LibreELEC-settings/scripts/backup-restore',
           'projects/Generic/filesystem/usr/lib/libreelec/hades-confirm',
           'projects/Generic/filesystem/usr/lib/libreelec/hades_screen.py',
           'projects/Generic/filesystem/usr/lib/libreelec/hades-systems-menu', 'packages/tools/grub/theme/src/make-boot-theme.py',
           'packages/tools/installer/scripts/hades-installer-screen', 'packages/tools/installer/scripts/hades-beside', CRYPT),
    'c': ('packages/sysutils/hades-verity/src/hades-ask.c', 'packages/sysutils/hades-picture/src/menu.c'),
}


def named():
    '''{number: files} of the texts of the screens that the start names, out of its code without its comments'''
    out = {}
    for kind, paths in NAMED.items():
        for path in paths:
            if not os.path.exists(os.path.join(TREE, path)):
                continue
            text = read(path)
            text = re.sub(r'//[^\n]*|/\*.*?\*/', '', text, flags=re.S) if kind == 'c' else re.sub(r'(?m)^\s*#.*', '', text)
            # (a tab of a line of C, or of Python, is no letter of its number)
            text = text.replace('\\t', ' ')
            for n in re.findall(r'(?<![\w.-])3[145]\d{3}(?![\w.-])', text):
                out.setdefault(int(n), set()).add(os.path.basename(path))
    return out


def texts(kit, lang):
    with open(os.path.join(kit, 'texts', lang), encoding='utf-8') as f:
        return {int(line.split(' ', 1)[0]): line.rstrip('\n').split(' ', 1)[1] for line in f}


# ---- the code

def decode(rows):
    '''what a code of squares says (byte mode, level M): the way of a reader, back from the squares to the bytes, with
    the wrong ones put right; ValueError where it cannot be read'''
    n = len(rows)
    version = (n - 17) // 4
    blocks = {1: (10, [16]), 2: (16, [28]), 3: (26, [44]), 4: (18, [32] * 2), 5: (24, [43] * 2), 6: (16, [27] * 4),
              7: (18, [31] * 4)}[version]
    form = 0
    for r, c in [(8, c) for c in (0, 1, 2, 3, 4, 5, 7, 8)] + [(r, 8) for r in (7, 5, 4, 3, 2, 1, 0)]:
        form = form << 1 | rows[r][c]
    form ^= 0x5412
    if form >> 13 != 0:
        raise ValueError('not level M')
    mask = form >> 10 & 7
    hide = [lambda r, c: (r + c) % 2, lambda r, c: r % 2, lambda r, c: c % 3, lambda r, c: (r + c) % 3,
            lambda r, c: (r // 2 + c // 3) % 2, lambda r, c: r * c % 2 + r * c % 3,
            lambda r, c: (r * c % 2 + r * c % 3) % 2, lambda r, c: ((r + c) % 2 + r * c % 3) % 2][mask]
    apart = [[r < 9 and c < 9 or r < 9 and c >= n - 8 or r >= n - 8 and c < 9 or r == 6 or c == 6 for c in range(n)]
             for r in range(n)]
    if version > 1:
        middle = 4 * version + 10
        for r in range(middle - 2, middle + 3):
            for c in range(middle - 2, middle + 3):
                apart[r][c] = True
    if version >= 7:
        raise ValueError('larger than this reads')
    bits, up, c = [], True, n - 1
    while c > 0:
        c -= c == 6
        for r in (range(n - 1, -1, -1) if up else range(n)):
            for k in (c, c - 1):
                if not apart[r][k]:
                    bits.append(rows[r][k] ^ (hide(r, k) == 0))
        up, c = not up, c - 2
    code = [int(''.join(map(str, map(int, bits[i:i + 8]))), 2) for i in range(0, len(bits) - 7, 8)]
    ecc, data = blocks
    parts = [[] for _ in data]
    at = 0
    for i in range(max(data)):
        for b, size in enumerate(data):
            if i < size:
                parts[b].append(code[at])
                at += 1
    for i in range(ecc):
        for b in range(len(data)):
            parts[b].append(code[at])
            at += 1
    exp, log, x = [0] * 512, [0] * 256, 1
    for i in range(255):
        exp[i] = exp[i + 255] = x
        log[x] = i
        x = x << 1 ^ (0x11d if x & 0x80 else 0)

    def mul(a, b):
        return exp[log[a] + log[b]] if a and b else 0

    def value(poly, x):
        y = 0
        for k in poly:
            y = mul(y, x) ^ k
        return y
    out = []
    for block, size in zip(parts, data):
        s = [value(block, exp[i]) for i in range(ecc)]
        if any(s):
            # (Berlekamp and Massey: the polynomial whose roots say which bytes are wrong; then each byte tried is solved)
            sigma, old, length, m, b = [1], [1], 0, 1, 1
            for i in range(ecc):
                d = s[i]
                for j in range(1, length + 1):
                    d ^= mul(sigma[j] if j < len(sigma) else 0, s[i - j])
                if d:
                    t = list(sigma)
                    f = mul(d, exp[255 - log[b]])
                    sigma += [0] * (len(old) + m - len(sigma))
                    for j, k in enumerate(old):
                        sigma[j + m] ^= mul(f, k)
                    if 2 * length <= i:
                        length, old, b, m = i + 1 - length, t, d, 1
                        continue
                m += 1
            wrong = [p for p in range(len(block)) if value(sigma[::-1], exp[(255 - (len(block) - 1 - p)) % 255]) == 0]
            if len(wrong) != length or 2 * length > ecc:
                raise ValueError('too much of it is wrong')
            rowsof = [[exp[(len(block) - 1 - p) * i % 255] for p in wrong] + [s[i]] for i in range(length)]
            for i in range(length):
                p = next((r for r in range(i, length) if rowsof[r][i]), None)
                if p is None:
                    raise ValueError('it cannot be put right')
                rowsof[i], rowsof[p] = rowsof[p], rowsof[i]
                f = exp[255 - log[rowsof[i][i]]]
                rowsof[i] = [mul(f, v) for v in rowsof[i]]
                for r in range(length):
                    if r != i and rowsof[r][i]:
                        g = rowsof[r][i]
                        rowsof[r] = [a ^ mul(g, v) for a, v in zip(rowsof[r], rowsof[i])]
            for p, r in zip(wrong, rowsof):
                block[p] ^= r[-1]
            if any(value(block, exp[i]) for i in range(ecc)):
                raise ValueError('it cannot be put right')
        out += block[:size]
    stream = ''.join(f'{b:08b}' for b in out)
    if stream[:4] != '0100':
        raise ValueError('not bytes')
    length = int(stream[4:12], 2)
    return bytes(int(stream[12 + 8 * i:20 + 8 * i], 2) for i in range(length)).decode('ascii')


# ---- the screens: one of each kind, with the longest that each place can have

DISK = '=Western Digital WD_BLACK SN850X HS 2000GB, 2000.4 GB'
SERIAL = 'S7DNNJ0WB12345678901'
KEYS = 'keys\tL U R R D D L U L R D U'
HELP = ['card\t-\tplain', 'code', 'cardtitle\t34744', 'cardline\t34745']
VERSION = 'cardline\t=LibreELEC (Hades 3.0): devel-20261222180313-3ea7eec'
NEW = 'the script autostart.sh, the add-on Some Long Name, the service example-with-a-name.service, 4 more'
SCREENS = {
    'update': ['layout\tring', 'title\t34715', 'line\t34716\t12.0.1\t13.0.0-rc2', 'step\tdone\t34718', 'step\tnow\t34719',
               'step\tnext\t34720', 'step\tnext\t34721', 'percent\t25'],
    'update-end': ['layout\tring', 'title\t34715', 'line\t34717', 'step\tdone\t34718', 'step\tdone\t34719',
                   'step\tdone\t34720', 'step\tnow\t34721', 'spin'],
    'back': ['layout\tring', 'title\t34724', 'line\t34725', 'spin'],
    'first': ['layout\tring', 'title\t34726', 'line\t34727', 'spin'],
    'first-again': ['layout\tring', 'title\t34728', 'line\t34729', 'count\t15'],
    'restart': ['layout\tring', 'title\t34723', 'count\t15'],
    'reset': ['layout\tring', 'title\t34730', 'line\t34731', 'spin'],
    'restore': ['layout\tring', 'title\t34732', 'line\t34733', 'spin'],
    'drive': ['layout\tside', 'title\t34734', 'line\t34735', 'card\tdrive\tplain', 'cardtitle\t' + DISK,
              'cardline\t34736\t' + SERIAL, 'card\tenter\ton', 'cardtitle\t34737', 'cardline\t34738', KEYS, 'typed\t5\t4',
              'card\toff\tplain', 'cardline\t34739', 'count\t60'],
    'stop': ['layout\tside', 'title\t34740', 'line\t34741', 'line\t=' + 'why it stopped, in the words of the log ' * 4,
             'card\toff\ton', 'cardtitle\t34742', 'cardline\t34743'] + HELP + ['count\t600'],
    'repair': ['layout\tside', 'title\t34746', 'line\t34747'] + HELP + ['count\t120'],
    'repairing': ['layout\tring', 'title\t34748', 'line\t34749', 'spin'],
    'no-repair': ['layout\tside', 'title\t34750', 'line\t34751', 'card\toff\ton', 'cardtitle\t34742', 'cardline\t34776'] + HELP,
    'waits': ['layout\tring', 'title\t34722', 'line\t34777', 'count\t5'],
    'reset-part': ['layout\tring', 'title\t34730', 'line\t34778', 'count\t5'],
    'not-restored': ['layout\tring', 'title\t34792', 'line\t34793',
                     'line\t34794\t/storage/backup/20261222180313-LibreELEC-backup.tar.not-restored.txt', 'count\t30'],
    'half-restored': ['layout\tring', 'title\t34792', 'line\t34795', 'count\t30'],
    'here': ['layout\tcard', 'card\ttv\ton', 'cardtitle\t34752'],
    'there': ['layout\tcard', 'card\ttv\tplain', 'cardtitle\t34753', 'cardline\t34754\tLG TV SSCR2'],
    'there-no-name': ['layout\tcard', 'card\ttv\tplain', 'cardtitle\t34753', 'cardline\t34755'],
    'one': ['layout\tcard', 'card\ttv\tplain', 'cardtitle\t34755', 'cardline\t34756'],
    'failed': ['layout\tside', 'title\t34757', 'line\t34758', 'card\tagain\tplain', 'cardtitle\t34759', 'cardline\t34760',
               'card\treport\tplain', 'cardtitle\t34761', 'cardline\t34762'] + HELP +
              [VERSION],
    'clean': ['layout\tcard', 'card\tinfo\tplain', 'cardtitle\t34763', 'cardline\t34764'],
    'new': ['layout\tcard', 'card\tinfo\tplain', 'cardline\t34662\t' + NEW],
    'unseen': ['layout\tcard', 'card\tinfo\tplain', 'cardline\t34691'],
    'system': ['layout\tside', 'title\t34765', 'line\t34766', 'card\tenter\ton', 'cardtitle\t34767', 'cardline\t34738', KEYS,
               'card\tenter\tplain', 'cardline\t34768', KEYS, 'count\t60'],
    'back-ask': ['layout\tside', 'title\t34724', 'line\t34774', 'card\tenter\ton', 'cardline\t34738', KEYS, 'count\t60'],
    'blue': ['layout\tring', 'title\t34769', 'line\t34770\tEnroll MOK', 'card\tlock\ton', 'carddigits\t=4821',
             'cardline\t34771', 'count\t30'],
    'renewed': ['layout\tcard', 'card\tlock\tplain', 'cardline\t34772'],
    'menus': ['layout\tring', 'title\t34773', 'line\t34723', 'spin'],
    'radeon': ['layout\tcard', 'card\ttv\tplain', 'cardtitle\t34848', 'cardline\t34849'],
}
# (3.1: a new version on trial that did not show its interface, and the one before that comes back)
SCREENS.update({
    'trial-ask': ['layout\tside', 'title\t35203', 'line\t35204\t13.0.0-rc2\t12.0.1', 'card\tagain\ton', 'cardtitle\t35205',
                  'cardline\t35206'] + HELP + ['count\t60'],
    'trial-look': ['layout\tring', 'title\t35207', 'line\t34717', 'spin'],
    'trial-back': ['layout\tring', 'title\t35203', 'line\t34717', 'spin'],
    'trial-failed': ['layout\tside', 'title\t34757', 'line\t35209', 'card\tagain\ton', 'cardtitle\t35208', 'cardline\t35210',
                     'card\treport\tplain', 'cardtitle\t34761', 'cardline\t34762'] + HELP + [VERSION],
})
for n in range(34031, 34040):
    SCREENS['not-%d' % n] = ['layout\tring', 'title\t34722', 'line\t%d\t123' % n, 'count\t30']
ASKED = {'once': [], 'always': [], 'menu': [], 'any': [], 'approved': [NEW], 'older': ['LibreELEC (Hades 2.0.1): devel-20261217'],
         'installer': [], 'line': [NEW], 'nokey': [], 'sealfail': [NEW], 'writable': [NEW], 'shell': ['hades_update_recover'],
         'rescue': ['hades_update_recover'], 'internal': [], 'boot': ['Windows Boot Manager'], 'systems': [NEW],
         'script': ['mount-storage.sh'], 'autorun': [NEW], 'clean': ['3'], 'other': [NEW], 'othersb': [NEW]}


def numbers():
    '''{what: number} of the questions, as hades-confirm has them'''
    found = re.search(r'^WHAT = \{(.*?)\}', read(NAMED['py'][1]), re.S | re.M)
    return {k: int(v) for k, v in re.findall(r"'(\w+)': (\d+)", found[1])}


for what, number in numbers().items():
    text = [str(number)] + ASKED.get(what, [])
    facts = {'protect': (34639, 34641, 34643), 'other': (34677, 34679, 34681), 'othersb': (34679, 34681), 'systems': (34701,)}
    SCREENS['ask-' + what] = (['layout\tside', 'title\t34775', 'line\t' + '\t'.join(text)] +
                              ['line\t%d' % n for n in facts.get(what, ())] +
                              ['card\tenter\ton', 'cardline\t31667\t60', KEYS, 'typed\t3',
                               'card\tinfo\tplain', 'cardline\t%d' % (31778 if what == 'installer' else 31668), 'count\t60'])
for name, fact in (('hades', 34702), ('manual', 35202)):
    SCREENS['ask-systems-' + name] = ['line\t%d' % fact if row == 'line\t34701' else row for row in SCREENS['ask-systems']]
for state in 'off', 'on':
    SCREENS['ask-keep-' + state] = [*SCREENS['ask-internal'][:-3], 'tick\t%s\t35241' % state, 'ticknote\t35244', *SCREENS['ask-internal'][-3:]]
SCREENS['ask-again'] = ['layout\tside', 'title\t34775', 'line\t31661', 'card\tenter\ton', 'cardline\t31669\t2',
                        'cardline\t31667\t60', KEYS, 'card\tinfo\tplain', 'cardline\t31668', 'count\t60']
SCREENS['ask-locked'] = ['layout\tside', 'title\t34775', 'line\t31661', 'card\tbutton\ton', 'cardline\t31671',
                         'cardline\t31673\t60', 'count\t60']
# (the encryption of the storage: hades-crypt, its Asker and its Progress)
OPENS, ASKS = ('34820', '34821\t600'), ('34822\t300',)


def typed(title, lines, digits, ends, *said):
    return ['layout\tside', 'title\t%d' % title, *('line\t%d' % n for n in lines), 'card\tenter\ton', *('cardline\t%d' % n for n in said),
            *('carddigits\t=' + d for d in digits), 'cardline\t34816', 'card\tinfo\tplain', *('cardline\t' + e for e in ends),
            'count\t' + ends[-1].split('\t')[1]]


GROUPS = ['   '.join(['123456'] * 4), '   '.join(['123456', '12[5]···', '······', '······'])]
SCREENS.update({
    'crypt-open': typed(34812, (34818, 34814, 34813), GROUPS, OPENS, 34817),
    'crypt-pin': typed(34812, (34819, 34815), ['\u2022' * 32], OPENS),
    'crypt-again': typed(34823, (34818, 34838, 34811), GROUPS, ASKS, 34817),
    'crypt-first': typed(34810, (34818, 34811), GROUPS, ASKS, 34817),
    'crypt-new': typed(34836, (34818, 34837), GROUPS, ASKS, 34817),
    'crypt-new-pin': typed(34810, (34839, 34833), ['\u2022' * 32], ASKS),
    'crypt-same-pin': typed(34812, (34835, 34833), ['\u2022' * 32], ASKS),
    'crypt-pin-again': typed(34812, (34834,), ['\u2022' * 32], ASKS),
    'crypt-wait': ['layout\tside', 'title\t34812', 'line\t34818', 'card\tenter\ton', 'cardline\t34840\t60', 'count\t60'],
    'crypt-keep': ['layout\tside', 'title\t34812', 'line\t34831', 'card\tenter\ton', 'cardline\t34832', 'count\t60'],
    'crypt-keep-pin': ['layout\tside', 'title\t34812', 'line\t34841', 'card\tenter\ton', 'cardline\t34832', 'count\t60'],
    'crypt-sure-off': ['layout\tside', 'title\t34812', 'line\t34830', 'card\tenter\ton', 'cardline\t34847', 'card\tinfo\tplain',
                       'cardline\t34822\t300', 'count\t300'],
    'crypt-sure-tpm': ['layout\tside', 'title\t34812', 'line\t34831', 'card\tenter\ton', 'cardline\t34832', 'card\tinfo\tplain',
                       'cardline\t34822\t300', 'count\t300'],
    'crypt-failed': ['layout\tside', 'title\t34842', 'line\t34844', 'card\tenter\ton', 'cardline\t34843', 'count\t60'],
    'crypt-on': ['layout\tring', 'title\t34823', 'line\t34825', 'line\t34826', 'step\tdone\t34827', 'step\tnow\t34828', 'step\tnext\t34829', 'percent\t42'],
    'crypt-off': ['layout\tring', 'title\t34824', 'line\t34825', 'step\tnow\t34827', 'step\tnext\t34828', 'step\tnext\t34829', 'spin'],
})


def draw(kit, wanted):
    '''[(name, scene, language, w, h, seconds, picture)] drawn: {name: the fields of its line}'''
    text = ''.join(f'## {name} {w} {h} {at} none{" picture" if picture else ""}\nlang\t{lang}\n' + '\n'.join(scene) + '\n'
                   for name, scene, lang, w, h, at, picture in wanted)
    run = subprocess.run(PROGRAM + [kit, WORK], input=text.encode(), capture_output=True)
    if run.returncode:
        return run.stderr.decode(errors='replace')
    out = {}
    for line in run.stdout.decode().splitlines():
        f = line.split()
        out[f[0]] = dict(lost=int(f[3]), ring=tuple(map(int, f[5:8])), light=tuple(map(int, f[9:11])), ms=int(f[12]))
    return out


def lost(kit, languages, sizes):
    '''the screens of those languages whose texts do not fit'''
    got = draw(kit, [(f'{name}/{lang}/{w}x{h}', scene, lang, w, h, -1, False)
                     for lang in languages for name, scene in SCREENS.items() for w, h in sizes])
    return [got] if isinstance(got, str) else [k for k, v in got.items() if v['lost']], got


def line_over(name, columns):
    '''by how much the line of light stands out in those columns of a picture that was drawn (its row and the two next to
    it, over what is ten rows from it), at its most: the mean of each forty pixels'''
    from PIL import Image
    with Image.open(os.path.join(WORK, name + '.ppm')) as p:
        grey = p.convert('L')
        w, h = grey.size
        px = grey.load()
    # (side_edge() of screens.c, and where the light breaks through)
    edge = min(400, 0.24 * w * 1080 / h) * h / 1080
    angle = -float(re.search(r'#define FIRST_LIGHT (-[0-9.]+)f', read('packages/sysutils/hades-picture/src/paint.c'))[1])
    y = round(h / 2 - min(250 * h / 1080, edge * 0.62) * math.sin(angle))
    most = 0
    for x in range(columns[0], columns[1] - 40, 40):
        rows = {d: sum(px[x + i, y + d] for i in range(40)) / 40 for d in (-10, -1, 0, 1, 10)}
        most = max(most, max(rows[-1], rows[0], rows[1]) - (rows[-10] + rows[10]) / 2)
    return most


def angle(v):
    '''where on its ring the light is, from the top, as part of a round'''
    (cx, cy, _), (x, y) = v['ring'], v['light']
    return math.atan2(x - cx, cy - y) / (2 * math.pi) % 1


# ---- the writing of the boot menu

THEME = os.path.join(TREE, 'packages/tools/grub/theme/hades')


def menu(kit, lang, out, *systems):
    '''the menu in that language into the folder out: whether it is drawn whole, and what the program says'''
    shutil.rmtree(out, ignore_errors=True)
    os.makedirs(out)
    run = subprocess.run(PROGRAM + [kit, 'menu', lang, THEME, out, *systems], capture_output=True)
    said = (run.stdout + run.stderr).decode(errors='replace').strip()
    return run.returncode == 0 and re.fullmatch(r'drawn [1-9]\d* cut 0', said) is not None, said


def pictures(folder):
    '''{its name: the pixels} of the pictures of a folder like the theme's'''
    from PIL import Image
    out = {}
    for at, _, names in os.walk(folder):
        for name in names:
            if name.endswith('.png'):
                with Image.open(os.path.join(at, name)) as p:
                    out[os.path.relpath(os.path.join(at, name), folder)] = (p.size, p.convert('RGBA').tobytes())
    return out


def menus(languages, english):
    drawn = os.path.join(WORK, 'menu')
    ok, said = menu(KIT, 'en_gb', drawn)
    new, kept = pictures(drawn), pictures(THEME)
    differ = sorted(n for n in new if kept.get(n) != new[n])
    check('the %d pictures of the menu in English are the ones that the tree keeps' % len(new),
          ok and len(new) > 200 and not differ, (' '.join(differ)[:300] or 'pixel by pixel') + '; ' + said)
    # (every picture of an entry that the tree keeps is one of those)
    left = sorted(n for n in kept if (os.sep + 'icons' + os.sep in n or os.path.basename(n) in
                                     ('heading.png', 'hint.png', 'count.png')) and n not in new)
    check('and there is no other in the tree', not left, ' '.join(left)[:300] or 'none')

    def one(lang):
        out = os.path.join(WORK, 'menu-' + lang)
        got = menu(KIT, lang, out)
        shutil.rmtree(out)
        return got
    with ThreadPoolExecutor(4) as pool:
        cut = [f'{lang}: {said}' for lang, (ok, said) in zip(languages, pool.map(one, languages)) if not ok]
    check('the menu in %d languages on every screen of the theme: no text is cut' % len(languages), not cut,
          ', '.join(cut)[:600] or 'all of them fit')
    systems = os.path.join(WORK, 'systems')
    for many, what in ((3, 'as rows'), (12, 'as a list')):
        with open(systems, 'w', encoding='utf-8') as f:
            f.writelines(f'000{n % 10}\t=Windows Boot Manager {n}\t34796\n' for n in range(many))
        ok, said = menu(KIT, 'de_de', drawn, systems)
        check('the systems of a computer, %d of them %s' % (many, what), ok, said)
    long = os.path.join(WORK, 'long')
    shutil.copytree(KIT, long)
    for number, text, what in ((34780, 'Start LibreELEC Hades ' * 9, 'an entry nine times as long is said to be cut (spoiled)'),
                               (34780, 'Start LibreElEC Hades', 'a letter that is another is seen in the pictures (spoiled)')):
        with open(os.path.join(long, 'texts', 'en_gb'), 'w', encoding='utf-8') as f:
            f.writelines(f'{n} {text if n == number else t}\n' for n, t in english.items())
        ok, said = menu(long, 'en_gb', drawn)
        if 'cut' in what:
            check(what, not ok and said.endswith('cut 1'), said)
        else:
            new = pictures(drawn)
            differ = [n for n in new if kept.get(n) != new[n]]
            check(what, ok and 16 <= len(differ) < len(new) / 2, '%d pictures of %d are others' % (len(differ), len(new)))
    shutil.rmtree(long)
    shutil.rmtree(drawn)


# ---- the versions of an update

UPDATES = (
    # (the names of the two systems in their os-release, and the line that the screen gets)
    ('LibreELEC (Hades 2.0.1): 12.80.0', 'LibreELEC (Hades 3.0): 13.0', '34716 2.0.1 3.0'),
    ('LibreELEC (Hades 3.0): devel-20261222', 'LibreELEC (Hades 3.0): devel-20261223', '34717'),
    ('LibreELEC (official): 12.0.2', 'LibreELEC (Hades 3.0): 13.0', '34717'),
    ('LibreELEC (Hades 2.0.1): 12.80.0', None, '34717'),
    ('LibreELEC (Hades 2.0.1): 12.80.0', 'LibreELEC (Hades $(id) `id`): 13.0', '34717'),
)


def updates(init):
    '''what the screen of an update says of each pair of UPDATES: the functions of the init, with the two systems in folders'''
    code = ''.join(re.search(r'(?ms)^%s\(\) \{\n.*?^\}\n' % name, init)[0] for name in ('hades_version_of', 'hades_screen_update'))
    said = []
    for n, names in enumerate(UPDATES):
        root = os.path.join(WORK, 'update-%d' % n)
        for folder, name in zip(('sysroot', 'update'), names):
            os.makedirs(os.path.join(root, folder, 'etc'))
            if name is not None:
                with open(os.path.join(root, folder, 'etc', 'os-release'), 'w', encoding='utf-8') as f:
                    f.write('NAME="LibreELEC"\nPRETTY_NAME="%s"\n' % name)
        script = code.replace(' /sysroot)', ' "$R/sysroot")').replace(' /update)', ' "$R/update")') + \
            'screen_new() { :; }; screen_steps() { :; }; screen_on() { :; }; screen_lang() { :; }\n' \
            'screen_line() { [ "$1" = line ] && shift && echo "$*"; }\nhades_screen_update\n'
        got = subprocess.run(['sh', '-c', script], env={'R': root, 'PATH': os.environ['PATH']}, capture_output=True, text=True)
        said.append((got.stdout + got.stderr).strip())
        shutil.rmtree(root)
    return said


def main():
    os.makedirs(WORK, exist_ok=True)
    languages = sorted(os.listdir(os.path.join(KIT, 'texts')))
    english = texts(KIT, 'en_gb')
    # -- what the console writes where no picture can be drawn
    told = {}
    for lang in os.listdir(os.path.join(KIT, 'console')):
        with open(os.path.join(KIT, 'console', lang), encoding='utf-8') as f:
            told[lang] = {int(n): t for n, t in (line.rstrip('\n').split(' ', 1) for line in f)}
    scripts = [os.path.join(TREE, n) for n in ('packages/mediacenter/kodi/scripts/kodi-display-notice',
                                               'packages/mediacenter/kodi/scripts/kodi-failed-notice',
                                               'packages/sysutils/hades-diag/scripts/output-check.sh')]
    asked = {int(n) for p in scripts for n in re.findall(r'screen_say "\$\{told\}" (\d+)', open(p, encoding='utf-8').read())}
    check('the console has what the scripts write on it, in English and the three Spanish',
          len(asked) == 16 and all(asked <= set(told.get(x, {})) for x in ('en_gb', 'es_es', 'es_ar', 'es_mx')),
          f'{sorted(asked)}, {sorted(told)}')
    # (a capital that the console lacks goes without its accent, and any quotation mark is a plain one)
    said = {x: {n: t.translate(str.maketrans('ÀÁÂÈÊËÌÍÎÏÒÓÔÙÚÛ‘’“”„', 'AAAEEEIIIIOOOUUU\'\'"""')) for n, t in texts(KIT, x).items()} for x in languages}
    whole = {x for x in languages if asked <= set(said[x]) and not any(c.encode('cp437', 'ignore') == b'' for n in asked for c in said[x][n])}
    check('the console writes a language that has it all and whose letters it has, and no other', set(told) == whole,
          f'{sorted(set(told) ^ whole)}')
    check('also German, which lacks only its quotation marks', 'de_de' in told, f'{sorted(told)}')
    check('and says in it what the screens say', all(t == said[x][n] for x in told for n, t in told[x].items()), '')

    # -- the texts
    where = named()
    missing = sorted(n for n in where if n not in english and any(n in r for r in (OWN, range(31660, 31675), range(31770, 31780))))
    check('every text that the start names is there', where and not missing, '%d named; missing: %s' % (len(where), missing or 'none'))
    unused = sorted(n for n in english if n in OWN and n not in where)
    check('every text of the screens is used', not unused, ' '.join(map(str, unused)) or 'all of them')
    shown = {int(n) for s in SCREENS.values() for line in s for n in re.findall(r'\t(3[145]\d{3})(?!\d)', line)}
    crypt = {int(n) for n in re.findall(r'(?m)^    (348\d\d): ', read(CRYPT))} if os.path.exists(os.path.join(TREE, CRYPT)) else set()
    check('the texts of the encryption of the storage are there, and each one is on a screen of this test', crypt and crypt <= set(english) and crypt <= shown,
          f'{len(crypt)}; {sorted(crypt - set(english) or crypt - shown)}')
    left = sorted(n for n in english if n in OWN and n not in INSTALLER and n not in MENU and n not in shown)
    check('every text of the screens is on a screen of this test', not left, ' '.join(map(str, left)) or 'all of them')
    # (a scene is in one language: a text that a language does not have would be in English among the others. The first
    # sentence of a question and its last word are of the console alone, which is in English for the languages without them)
    half = [f'{lang} {n}' for lang in languages for n in sorted(set(english) - {31660, 31674} - set(texts(KIT, lang)))]
    check('every text of the screens is in each of the %d languages' % len(languages), len(languages) > 60 and not half,
          f'{len(half)}: {" ".join(half[:6])}' if half else 'none is half in English')
    spoiled = dict(english)
    spoiled.pop(34715, None)
    check('a text that is taken away is missed (spoiled)', 34715 in where and 34715 not in spoiled)

    # -- the versions of an update
    init, want = read(INIT + 'init'), [u[2] for u in UPDATES]
    said = updates(init)
    check('an update says from which version to which, where that says something', said == want, ' / '.join(said))
    said = updates(init.replace(' && [ "$from" != "$to" ]', ''))
    check('from a version to the same one is seen (spoiled)', said[1] == '34716 3.0 3.0' and said[0] == want[0], said[1])

    # -- every language on every size
    bad, _ = lost(KIT, languages, SIZES)
    check('%d screens in %d languages on %s: no text is cut' % (len(SCREENS), len(languages), ' '.join('%dx%d' % s for s in SIZES)),
          not bad, ', '.join(bad)[:900] or 'all of them fit')
    long = os.path.join(WORK, 'long')
    shutil.rmtree(long, ignore_errors=True)
    shutil.copytree(KIT, long)
    with open(os.path.join(long, 'texts', 'en_gb'), 'w', encoding='utf-8') as f:
        f.writelines(f'{n} {(t + " ") * 40 if n == 34725 else t}\n' for n, t in english.items())
    bad, _ = lost(long, ['en_gb'], SIZES[:1])
    check('a text forty times as long is said to be cut (spoiled)', bad == ['back/en_gb/1920x1080'], ' '.join(bad)[:200])
    shutil.rmtree(long)

    # -- what moves
    ring = ['layout\tring', 'title\t34715']
    moving = [(f'p{p}', ring + [f'percent\t{p}'], 'en_gb', 1920, 1080, 30, False) for p in (0, 25, 50, 75)] + \
             [(f's{int(at * 10)}', ring + ['spin'], 'en_gb', 1920, 1080, at, False) for at in (0.3, 0.75, 1.5, 2.25)] + \
             [(f'c{at}', ring + ['count\t20'], 'en_gb', 1920, 1080, at, False) for at in (5, 10)]
    got = draw(KIT, moving)
    if isinstance(got, str):
        check('what moves is drawn', False, got[:300])
    else:
        for name, want in (('p0', 0), ('p25', .25), ('p50', .5), ('p75', .75), ('s3', .1), ('s7', .25), ('s15', .5),
                           ('s22', .75), ('c5', .75), ('c10', .5)):
            off = abs((angle(got[name]) - want + .5) % 1 - .5)
            check(f'the light of {name} is at {want:.2f} of the ring', off < 0.02, f'{angle(got[name]):.3f}')
        off = abs((angle(got['p25']) - .5 + .5) % 1 - .5)
        check('a light a quarter further is seen (spoiled)', off > 0.02)

    # -- the line of light
    ltr, rtl = 'en_gb', next((x for x in ('he_il', 'ar_sa', 'fa_ir') if x in languages), None)
    beside = ['layout\tside', 'title\t34765']
    got = draw(KIT, [(f'line-{lang}', beside, lang, 1920, 1080, 0, True) for lang in (ltr, rtl) if lang])
    check('a screen with its words beside the eclipse is drawn, at the right and at the left', rtl and not isinstance(got, str), str(got)[:300])
    if rtl and not isinstance(got, str):
        for lang, words, gap in ((ltr, (858, 1810), (650, 730)), (rtl, (110, 1062), (1190, 1270))):
            over, there = line_over('line-' + lang, words), line_over('line-' + lang, gap)
            check(f'{lang}: the line of light is not over the words', over < 1.5, f'{over:.1f} of 255 at its most')
            check(f'{lang}: and it is beside the eclipse, where it is seen (spoiled)', there > 3, f'{there:.1f} of 255')

    # -- a card that is alone in the middle, and the digits of a code
    from PIL import Image

    def near(name, colour, rows=(0, 1)):
        '''the columns, from the left and from the right, and how many points, that are of that colour in those rows'''
        with Image.open(os.path.join(WORK, name + '.ppm')) as p:
            w, h = p.size
            px, want = p.convert('RGB').crop((0, int(rows[0] * h), w, int(rows[1] * h))).tobytes(), bytes(colour)
        at = [i // 3 % w for i in range(0, len(px), 3) if px[i:i + 3] == want]
        return (min(at), w - 1 - max(at), len(at)) if at else (0, 0, 0)
    plate, warm = (0x17, 0x18, 0x1d), (0xff, 0xde, 0xb3)
    several = SCREENS['there'] + ['card\tinfo\tplain', 'cardline\t34756']
    got = draw(KIT, [(f'card-{lang}', SCREENS['there'], lang, 1920, 1080, 0, True) for lang in (ltr, rtl)] +
               [('cards', several, ltr, 1920, 1080, 0, True)])
    ok = not isinstance(got, str)
    check('a card alone and two of them are drawn', ok, str(got)[:300])
    for lang in (ltr, rtl) if ok else ():
        left, right, _ = near('card-' + lang, plate, (0.75, 1))
        check(f'{lang}: a card alone is as wide as what it says, in the middle', left > 480 and abs(left - right) < 4, f'{left} and {right} of 1920 at its sides')
    if ok:
        left, right, _ = near('cards', plate, (0.75, 1))
        check('and two of them are wider, as there is room (spoiled)', 0 < left < near('card-' + ltr, plate, (0.75, 1))[0] - 50, f'{left} and {right}')
    got = draw(KIT, [('arrow-' + lang, ['layout\tcard', 'card\t-\tplain', 'cardtitle\t=→'], lang, 1920, 1080, 0, True) for lang in (ltr, rtl)])
    check('a card with an arrow alone is drawn', not isinstance(got, str), str(got)[:300])
    for lang in (ltr, rtl) if not isinstance(got, str) else ():
        with Image.open(os.path.join(WORK, f'arrow-{lang}.ppm')) as p:
            grey = p.convert('L').crop((0, 840, 1920, 1080)).point(lambda v: 255 * (v > 200))
            left, top, right, bottom = grey.getbbox() or (0, 0, 0, 0)
            above = grey.crop((left, top, right, top + (bottom - top) // 3)).getbbox() or (0, 0, 0, 0)
        check(f'{lang}: the arrow of a key points to the right in every language, and is as large as the letters',
              right - left > 20 and 12 < bottom - top < 40 and above[0] > (right - left) * 0.5, f'{(left, top, right, bottom)}, {above}')
    codes = {'chosen': '12[5]···', 'later': '125[5]··', 'next': '12_···', 'none': '125···'}
    got = draw(KIT, [(f'digits-{name}-{lang}', ['layout\tring', 'title\t34812', 'card\t-\ton', 'carddigits\t=' + code], lang, 1920, 1080, 0, True)
                     for lang in (ltr, rtl) for name, code in codes.items()])
    ok = not isinstance(got, str)
    check('the digits of a code are drawn', ok, str(got)[:300])
    for lang in (ltr, rtl) if ok else ():
        size = {name: near(f'digits-{name}-{lang}', warm) for name in codes}
        check(f'{lang}: the digit that is being chosen stands on a plate, and so does the place of the next one',
              size['chosen'][2] > 500 and size['next'][2] > size['chosen'][2], str(size))
        check(f'{lang}: the one after it is at its right, in every language', size['later'][0] > size['chosen'][0] + 15, f"{size['chosen'][0]}, {size['later'][0]}")
        check(f'{lang}: and there is no such plate where none is chosen (spoiled)', size['none'][2] == 0, str(size['none']))

    # -- the code
    address = re.search(r'^HADES_HELP_ADDRESS="(.*)"$', read('packages/sysutils/hades-picture/package.mk'), re.M)[1]
    with open(os.path.join(KIT, 'help.qr'), encoding='ascii') as f:
        rows = [[int(c) for c in line.strip()] for line in f]
    try:
        said = decode(rows)
    except (ValueError, KeyError) as e:
        said = f'not read: {e}'
    check('the code says the address of the recipe', said == address, said)
    random.seed(5)
    n = len(rows)
    worn = [list(r) for r in rows]
    # (a tenth of it hidden: a stain, not here and there)
    for r in range(n // 3, n // 3 + 9):
        for c in range(n // 2 - 4, n // 2 + 7):
            worn[r][c] = random.randrange(2)
    try:
        said = decode(worn)
    except ValueError as e:
        said = f'not read: {e}'
    check('and still does with a stain of 9 by 11 squares on it', said == address and worn != rows, said)
    for r in range(9, n - 9):
        for c in range(9, n):
            worn[r][c] = random.randrange(2)
    try:
        said = decode(worn)
    except (ValueError, IndexError) as e:
        said = f'not read: {e}'
    check('a code that is mostly noise is not read (spoiled)', said != address, said[:80])
    guide = address.rpartition('/main/')[2]
    check('the address is a guide of this tree', re.match(r'https://github\.com/hadesdevls/LibreELEC-Hades/blob/main/', address) and
          os.path.isfile(os.path.join(TREE, guide)), guide)

    # -- the boot menu
    menus(languages, english)
    print(f'screens: {passed} checks passed, {failed} failed')
    return 1 if failed else 0


sys.exit(main())
