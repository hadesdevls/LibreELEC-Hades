# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""make_art.py <add-on folder> <font.ttf>: the pictures of the made-up films and series of shelves/main.py."""

import colorsys
import math
import os
import random
import re
import sys

from PIL import Image, ImageDraw, ImageFont

FOLDER, FONT = sys.argv[1:3]
with open(os.path.join(FOLDER, 'main.py'), encoding='utf-8') as source:
    CODE = source.read()


def names(which):
    return re.findall(r"'([^']+)'", re.search(rf'^{which} = \((.*?)\)\n', CODE, re.S | re.M).group(1))


def tone(hue, light, strength=0.55):
    return tuple(int(255 * part) for part in colorsys.hls_to_rgb(hue % 1, light, strength))


def scene(size, seed):
    """A sky, a sun or a moon, and hills."""
    dice = random.Random(seed)
    width, height = size
    hue = dice.random()
    column = Image.new('RGB', (1, height))
    for y in range(height):
        part = y / height
        low, high = tone(hue, 0.12), tone(hue + 0.12, 0.55)
        column.putpixel((0, y), tuple(int(a + (b - a) * part) for a, b in zip(low, high)))
    image = column.resize(size)
    draw = ImageDraw.Draw(image)
    radius = int(width * dice.uniform(0.08, 0.16))
    x, y = int(width * dice.uniform(0.2, 0.8)), int(height * dice.uniform(0.25, 0.45))
    draw.ellipse((x - radius, y - radius, x + radius, y + radius), fill=tone(hue + 0.15, 0.85))
    for layer in range(4):
        base, wave, phase = height * (0.55 + 0.11 * layer), dice.uniform(0.02, 0.07) * height, dice.random() * 9
        line = [(at, base + wave * math.sin(at / width * (5 + 2 * layer) + phase)) for at in range(0, width + 8, 8)]
        draw.polygon([*line, (width, height), (0, height)], fill=tone(hue + 0.02 * layer, 0.30 - 0.065 * layer))
    return image


def written(image, title):
    draw = ImageDraw.Draw(image)
    font = ImageFont.truetype(FONT, 54)
    lines, line = [], ''
    for word in title.split():
        if line and draw.textlength(f'{line} {word}', font=font) > image.width - 70:
            lines.append(line)
            line = word
        else:
            line = f'{line} {word}'.strip()
    lines.append(line)
    y = image.height - 60 - 58 * len(lines)
    for text in lines:
        draw.text((36, y), text, font=font, fill='white')
        y += 58
    return image


os.makedirs(os.path.join(FOLDER, 'art'), exist_ok=True)
for kind, titles in (('film', names('FILMS')), ('show', names('SHOWS'))):
    for number, title in enumerate(titles):
        path = os.path.join(FOLDER, 'art', f'{kind}-{number:02}')
        written(scene((500, 750), f'{kind}{number}'), title).save(f'{path}-poster.jpg', quality=82)
        scene((1280, 720), f'{kind}{number}').save(f'{path}-fanart.jpg', quality=82)
icon = scene((256, 256), 'icon')
icon.save(os.path.join(FOLDER, 'icon.png'))
