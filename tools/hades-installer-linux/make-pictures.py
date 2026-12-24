#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Writes the pictures of the window of the installer for Linux into it (PICTURES): Tk 8.6 reads PNG, not JPEG, and makes
# no picture smaller smoothly, so each one is there at the sizes that the window uses. They are those of the installer for
# Windows (tools/hades-installer): the eclipse of the black panels (look/eclipse.jpg, which make-eclipse.py draws) and the
# icon (app.ico). Needs Python 3 with Pillow.
#
#   make-pictures.py [--check] <folder of the installer for Windows> <LibreELEC-Hades-Installer.py>
import base64
import io
import os
import sys
import textwrap

from PIL import Image, ImageChops, ImageDraw

CENTRE, RADIUS = (780, 505), 214       # (of look/eclipse.jpg: make-eclipse.py)
RADII, DISCS, COLOURS = (82, 110, 150, 200), (50, 62, 75, 88, 100), 128
SIDE, ABOVE, BELOW = 1.9, 1.75, 2.0    # (what is kept around the disk, in radii of it: the window counts on ABOVE)
FADE = 1.1                             # (from here, in radii, its light goes out little by little)
BEGIN, END = '# ---- PICTURES: ', '# ---- end of PICTURES\n'


def png(im):
    out = io.BytesIO()
    im.save(out, 'PNG', optimize=True)
    return out.getvalue()


def smooth(x):
    x = min(1, max(0, x))
    return x * x * (3 - 2 * x)


def eclipse(source, r):
    k = r / RADIUS
    im = source.resize((round(source.width * k), round(source.height * k)), Image.LANCZOS)
    x, y = round(CENTRE[0] * k), round(CENTRE[1] * k)
    im = im.crop((x - round(SIDE * r), y - round(ABOVE * r), x + round(SIDE * r), y + round(BELOW * r)))
    # (its light goes out before its edges, and in a circle around the disk, so that the picture has no outline of its own on a
    # black panel)
    end = round(min(SIDE, ABOVE) * r)
    light = Image.radial_gradient('L').resize((2 * end, 2 * end), Image.BICUBIC).point(
        [round(255 * smooth((1 - x / 255 * 2 ** 0.5) * end / r / (end / r - FADE))) for x in range(256)])  # (255: its corners)
    mask = Image.new('L', im.size, 0)
    mask.paste(light, (round(SIDE * r) - end, round(ABOVE * r) - end))
    im = ImageChops.multiply(im, Image.merge('RGB', (mask,) * 3))
    # (few colours, mixed finely where the light goes out slowly: a palette alone would draw steps there)
    few = im.quantize(COLOURS, method=Image.Quantize.MEDIANCUT)
    return png(im.quantize(COLOURS, palette=few, dither=Image.Dither.FLOYDSTEINBERG))


def disc(source, size):
    '''The eclipse alone, round, for the bar at the left: its light ends where it is cut.'''
    r, k = round(1.32 * RADIUS), 4
    im = source.crop((CENTRE[0] - r, CENTRE[1] - r, CENTRE[0] + r, CENTRE[1] + r)).resize((size, size), Image.LANCZOS)
    mask = Image.new('L', (size * k, size * k), 0)
    ImageDraw.Draw(mask).ellipse((k, k, size * k - k - 1, size * k - k - 1), fill=255)
    im.putalpha(mask.resize((size, size), Image.LANCZOS))
    return png(im)


def icon(path):
    im = Image.open(path)
    im.size = (64, 64)
    im.load()
    return png(im.convert('RGBA'))


def main():
    check, (folder, program) = '--check' in sys.argv, [a for a in sys.argv[1:] if a != '--check']
    source = Image.open(os.path.join(folder, 'look', 'eclipse.jpg')).convert('RGB')
    kinds = {'eclipse': {r: eclipse(source, r) for r in RADII},
             'disc': {n: disc(source, n) for n in DISCS}, 'icon': {64: icon(os.path.join(folder, 'app.ico'))}}
    lines = [BEGIN + 'tools/hades-installer-linux/make-pictures.py writes them (not by hand)', 'PICTURES = {']
    for kind, sizes in kinds.items():
        lines.append(f"    '{kind}': {{")
        for n, data in sizes.items():
            lines.append(f'        {n}: (')
            lines += [f"            '{x}'" for x in textwrap.wrap(base64.b64encode(data).decode(), 116)]
            lines[-1] += '),'
        lines.append('    },')
    text = '\n'.join(lines + ['}']) + '\n' + END
    with open(program, encoding='utf-8') as f:
        whole = f.read()
    before, after = whole.split(BEGIN, 1)[0], whole.split(END, 1)[1]
    if check:
        print('the same' if before + text + after == whole else 'NOT the same')
        return 0 if before + text + after == whole else 1
    with open(program, 'w', encoding='utf-8', newline='\n') as f:
        f.write(before + text + after)
    print({kind: {n: len(x) for n, x in sizes.items()} for kind, sizes in kinds.items()})
    return 0


if __name__ == '__main__':
    sys.exit(main())
