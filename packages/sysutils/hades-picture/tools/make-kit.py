#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
'''What the screens before the interface are drawn with (hades-picture, screens.h), made when the image is built:

  <out>/texts/<language>   the texts of TEXTS, each "<number> <text>", from the catalogs of LibreELEC-settings (which
                           is where they are translated); what a language lacks is left out, and is said in English
  <out>/console/<language> the texts of CONSOLE, the same way, of each language that has them all with letters that the
                           console can show
  <out>/fonts/<nn>-<name>  the typefaces, in the order in which a letter is looked for: the first one whole, the
                           others with the letters of those texts that none before them has
  <out>/help.qr            the code of the address of the help, rows of 1 (dark) and 0

  make-kit.py --out <folder> --settings <source of LibreELEC-settings> --subset <subset-font> --help-address <address>
              <typeface>...

Run with python3 -I on the build host.'''

import argparse
import os
import re
import shutil
import subprocess
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import qr    # noqa: E402

ENGLISH = 'en_gb'
# The texts that a scene can name (tools/regress/boot/screens_test.py looks for each number that a script or a program
# of the start names): the questions at the computer, why an update was not installed, what starts by itself, a start
# with nothing of the person, and the screens themselves.
TEXTS = ((31600, 31600), (31660, 31674), (31770, 31779), (31840, 31840), (31914, 31914), (34031, 34039), (34600, 34600),
         (34633, 34634), (34639, 34639), (34641, 34641), (34643, 34643), (34662, 34662), (34664, 34664), (34672, 34672),
         (34677, 34681), (34691, 34691), (34700, 34702), (34715, 34799), (35241, 35242), (35244, 35244),
         (34807, 34844), (34846, 34849), (35000, 35149), (35202, 35210))
# What the console writes where no picture can be drawn (kodi-display-notice, kodi-failed-notice, output-check.sh). Its font has the letters
# of code page 437, as the map of the kernel (drivers/tty/vt/cp437.uni)
CONSOLE = (*range(34755, 34763), 34807, 34808, 34809, 34848, 34849, 35208, 35209, 35210)
# (one letter that it lacks and a reader does not miss is no reason to write in English: the capital goes without its accent, and the quotation
# marks are the plain ones; hades-installer-screen does the same)
PLAIN = str.maketrans('ÀÁÂÈÊËÌÍÎÏÒÓÔÙÚÛ‘’“”„', 'AAAEEEIIIIOOOUUU\'\'"""')
# (letters of the names of a drive or of a file that no text needs: Latin, Greek and Cyrillic)
ALWAYS = ((0x20, 0x7e), (0xa0, 0x17f), (0x370, 0x3ff), (0x400, 0x45f), (0x2010, 0x2026), (0x20ac, 0x20ac))

ENTRY = re.compile(r'^msgctxt "#(\d+)"\nmsgid ((?:".*"\n?)+)msgstr ((?:".*"\n?)+)', re.M)


def quoted(text):
    '''The text of the quoted lines of a catalog, "\\n" as two characters (a scene is lines).'''
    out = ''.join(line[1:-1] for line in text.strip().split('\n'))
    return out.replace('\\"', '"').replace('\\\\', '\\').strip()


def places(text):
    '''%s, %d and %1$s as {0}, {1}...: what a scene puts there.'''
    n = -1

    def place(m):
        nonlocal n
        if m[0] == '%%':
            return '%'
        n += 1
        return '{%d}' % (int(m[1]) - 1 if m[1] else n)
    return re.sub(r'%(?:%|(?:(\d)\$)?[sd])', place, text)


def catalogs(settings):
    folder = os.path.join(settings, 'resources', 'language')
    for name in sorted(os.listdir(folder)):
        path = os.path.join(folder, name, 'strings.po')
        if name.startswith('resource.language.') and os.path.isfile(path):
            lang = name[len('resource.language.'):].lower()
            texts = {}
            with open(path, encoding='utf-8') as f:
                for m in ENTRY.finditer(f.read()):
                    number = int(m[1])
                    if any(a <= number <= b for a, b in TEXTS):
                        text = places(quoted(m[2] if lang == ENGLISH else m[3]))
                        if text:
                            texts[number] = text
            yield lang, texts


def on_console(texts):
    said = [texts.get(n, '').translate(PLAIN) for n in CONSOLE]
    return all(said) and not any(c.encode('cp437', 'ignore') == b'' for t in said for c in t)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--out', required=True)
    ap.add_argument('--settings', required=True)
    ap.add_argument('--subset', required=True)
    ap.add_argument('--help-address', required=True)
    ap.add_argument('fonts', nargs='+')
    a = ap.parse_args()

    shutil.rmtree(a.out, ignore_errors=True)
    for d in ('texts', 'console', 'fonts'):
        os.makedirs(os.path.join(a.out, d))
    all_texts = dict(catalogs(a.settings))
    if not all_texts.get(ENGLISH):
        sys.exit(f'make-kit: no texts of {ENGLISH} in {a.settings}')
    letters = {c for lo, hi in ALWAYS for c in range(lo, hi + 1)}
    for lang, texts in all_texts.items():
        for number, text in texts.items():
            # (a translation that names another number of places than the English one would show a hole)
            if set(re.findall(r'\{\d\}', text)) != set(re.findall(r'\{\d\}', all_texts[ENGLISH].get(number, ''))):
                sys.exit(f'make-kit: text {number} of {lang} has other places than in {ENGLISH}: {text}')
        if texts:
            with open(os.path.join(a.out, 'texts', lang), 'w', encoding='utf-8', newline='\n') as f:
                f.writelines(f'{n} {t}\n' for n, t in sorted(texts.items()))
            letters |= {ord(c) for t in texts.values() for c in t}
        if on_console(texts):
            with open(os.path.join(a.out, 'console', lang), 'w', encoding='utf-8', newline='\n') as f:
                f.writelines(f'{n} {texts[n].translate(PLAIN)}\n' for n in CONSOLE)
        elif lang == ENGLISH:
            sys.exit('make-kit: the console cannot write its notices in English')

    letters.discard(0x0a)
    must = {ord(c) for texts in all_texts.values() for t in texts.values() for c in t}
    for i, font in enumerate(a.fonts):
        has = {int(x, 16) for x in subprocess.run([a.subset, font], check=True, capture_output=True, text=True).stdout.split()}
        mine = letters & has
        out = os.path.join(a.out, 'fonts', f'{i:02d}-{os.path.basename(font)}')
        if not i:
            shutil.copyfile(font, out)
        elif mine:
            subprocess.run([a.subset, font, out], check=True, input=''.join(f'{c:x}\n' for c in sorted(mine)), text=True)
        if os.path.exists(out):
            os.chmod(out, 0o644)
            print(f'make-kit: {os.path.basename(out)}: {len(mine)} letters, {os.path.getsize(out)} bytes')
        letters -= has
    # (joiners and marks of direction have no picture of their own)
    lost = sorted(c for c in letters & must if not 0x200b <= c <= 0x200f and c not in (0x2060, 0xfeff))
    if lost:
        sys.exit('make-kit: no typeface has ' + ' '.join(f'U+{c:04X}' for c in lost))

    with open(os.path.join(a.out, 'help.qr'), 'w', encoding='ascii', newline='\n') as f:
        for row in qr.encode(a.help_address.encode('ascii')):
            f.write(''.join('1' if x else '0' for x in row) + '\n')
    with open(os.path.join(a.out, 'help.address'), 'w', encoding='ascii', newline='\n') as f:
        f.write(a.help_address + '\n')


main()
