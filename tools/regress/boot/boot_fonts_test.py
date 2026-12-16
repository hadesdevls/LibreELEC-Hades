#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""boot_fonts_test.py <tree> <Liberation> <work folder>: the fonts of the theme of GRUB that the tree keeps
(packages/tools/grub/theme/hades/fonts: jost-*.pf2, mono-*.pf2, OFL.txt and mono-LICENSE.txt) are what
make-boot-theme.py makes of their sources. The theme is made again here, by packages/tools/grub/theme/src/
make-boot-theme.py of the tree with its sources (Jost of packages/mediacenter/kodi/brand/src, the brand script, the
splash screens of distributions/LibreELEC/splash; Liberation Mono and its LICENSE from <Liberation>, the archive of
liberation-fonts-ttf unpacked), and its folder of fonts is compared with the tree's byte for byte, both ways: every file
of each is in the other, with the same bytes. The comparison must fail on a copy of the tree's fonts with one byte of a
font changed, one without a font, one with a file more, and on a copy of the fonts made here with one byte changed.
Needs Python 3 with Pillow and NumPy (as make-boot-theme.py). The last line: ALL PASSED, or N FAILED."""
import hashlib
import os
import shutil
import subprocess
import sys

TREE, LIB, WORK = sys.argv[1:4]
THEME = os.path.join(TREE, 'packages', 'tools', 'grub', 'theme')
KEPT = os.path.join(THEME, 'hades', 'fonts')
BRAND = os.path.join(TREE, 'packages', 'mediacenter', 'kodi', 'brand', 'src')
failed = 0


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


def files(folder):
    return {n: open(os.path.join(folder, n), 'rb').read() for n in sorted(os.listdir(folder))
            if os.path.isfile(os.path.join(folder, n))}


def differ(a, b):
    """what differs between two folders of fonts, both ways: [] when each file of each is in the other, the same"""
    fa, fb = files(a), files(b)
    return ([f'{n}: only in {a}' for n in fa if n not in fb] + [f'{n}: only in {b}' for n in fb if n not in fa] +
            [f'{n}: {len(fa[n])} and {len(fb[n])} bytes, first difference at {first(fa[n], fb[n])}'
             for n in fa if n in fb and fa[n] != fb[n]])


def first(x, y):
    return next((i for i, (p, q) in enumerate(zip(x, y)) if p != q), min(len(x), len(y)))


def flip(folder, name):
    p = os.path.join(folder, name)
    data = bytearray(open(p, 'rb').read())
    data[len(data) // 2] ^= 0x01
    open(p, 'wb').write(bytes(data))


shutil.rmtree(WORK, ignore_errors=True)
out, bios = os.path.join(WORK, 'out'), os.path.join(WORK, 'bios')
os.makedirs(out)
os.makedirs(bios)
mono = os.path.join(LIB, 'LiberationMono-Regular.ttf')
licence = os.path.join(LIB, 'LICENSE')
say(os.path.isfile(mono) and os.path.isfile(licence), f'Liberation Mono and its LICENSE in {LIB}')
cmd = [sys.executable, '-I', '-B', os.path.join(THEME, 'src', 'make-boot-theme.py'),
       '--jost', os.path.join(BRAND, 'Jost-VariableFont_wght.ttf'), '--brand', os.path.join(BRAND, 'make-brand-images.py'),
       '--out', out, '--bios-out', bios, '--splash', os.path.join(TREE, 'distributions', 'LibreELEC', 'splash'),
       '--mono', mono, '--mono-licence', licence]
run = subprocess.run(cmd, capture_output=True, text=True)
print(run.stdout[-2000:] + run.stderr[-2000:], end='')
say(run.returncode == 0, f'make-boot-theme.py made the theme again (status {run.returncode})')
made = os.path.join(out, 'fonts')
if run.returncode == 0 and os.path.isdir(made) and os.path.isdir(KEPT):
    kept = files(KEPT)
    pf2 = [n for n in kept if n.endswith('.pf2')]
    say(len(pf2) >= 2 and any(n.startswith('jost-') for n in pf2) and any(n.startswith('mono-') for n in pf2) and
        'OFL.txt' in kept and 'mono-LICENSE.txt' in kept,
        f'the tree keeps {len(pf2)} fonts of Jost and of Liberation Mono, and their licences')
    d = differ(KEPT, made)
    for line in d:
        print('  ' + line)
    say(not d, f'the fonts of the tree are the fonts made again, byte for byte, both ways ({len(kept)} files)')
    for n in sorted(kept):
        print(f'  {hashlib.sha256(kept[n]).hexdigest()}  {n}')
    # (the comparison itself: each change must be seen)
    cases = []
    c = os.path.join(WORK, 'kept-flip')
    shutil.copytree(KEPT, c)
    flip(c, pf2[0])
    cases.append((f'one byte of {pf2[0]} of the tree changed', c, made))
    c = os.path.join(WORK, 'kept-less')
    shutil.copytree(KEPT, c)
    os.remove(os.path.join(c, pf2[-1]))
    cases.append((f'{pf2[-1]} taken out of the tree', c, made))
    c = os.path.join(WORK, 'kept-more')
    shutil.copytree(KEPT, c)
    shutil.copyfile(os.path.join(c, pf2[0]), os.path.join(c, 'jost-99.pf2'))
    cases.append(('a font more in the tree', c, made))
    c = os.path.join(WORK, 'made-flip')
    shutil.copytree(made, c)
    flip(c, pf2[-1])
    cases.append((f'one byte of {pf2[-1]} made here changed', KEPT, c))
    for what, a, b in cases:
        d = differ(a, b)
        say(len(d) == 1, f'mutation: {what}: caught ({d[0] if d else "not seen"})')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
