#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""walk_media.py <folder> <clip.avi>: the made-up films, series, songs and pictures of skin_walk.sh.

Everything is drawn here: titles that do not exist, posters of plain shapes, tones as music. The clip stands for
every video."""
import math
import os
import shutil
import struct
import sys
import wave

from PIL import Image, ImageDraw

root, clip = sys.argv[1:]
FILMS = [('The Quiet Harbour', 2024, (28, 62, 92), 'Drama', 7.9),
         ('Midnight Over Alder Street', 2023, (92, 34, 52), 'Thriller', 7.1),
         ('Paper Lanterns', 2021, (150, 92, 30), 'Animation', 8.3),
         ('A Long Way Down to the Sea and Back Again', 2019, (36, 96, 70), 'Adventure', 6.8)]
PLOT = ('A keeper of a small harbour finds a boat that nobody is waiting for, and three people who all say that it is '
        'theirs. ') * 4


def folder(*parts):
    path = os.path.join(root, *parts)
    os.makedirs(path, exist_ok=True)
    return path


def write(path, text):
    with open(path, 'w', encoding='utf-8') as out:
        out.write('<?xml version="1.0" encoding="UTF-8" standalone="yes"?>\n' + text)


def tag(path, **frames):
    """An ID3v2.3 tag in the wave file: Kodi's library takes only songs that have one."""
    body = b''.join(k.encode() + struct.pack('>IH', len(v) + 1, 0) + b'\0' + v.encode('latin-1') for k, v in frames.items())
    size = bytes((len(body) >> s) & 127 for s in (21, 14, 7, 0))
    data = b'ID3\3\0\0' + size + body
    data += b'\0' * (len(data) % 2)
    with open(path, 'r+b') as out:
        out.seek(0, os.SEEK_END)
        out.write(b'id3 ' + struct.pack('<I', len(data)) + data)
        total = out.tell()
        out.seek(4)
        out.write(struct.pack('<I', total - 8))


def art(path, size, colour, title):
    width, height = size
    image = Image.new('RGB', size)
    draw = ImageDraw.Draw(image)
    for y in range(height):
        k = 1.4 - y / height
        draw.line([(0, y), (width, y)], fill=tuple(min(255, int(c * k)) for c in colour))
    r = min(size) // 4
    draw.ellipse([width // 2 - r, height // 3 - r, width // 2 + r, height // 3 + r], fill=(236, 226, 204))
    draw.rectangle([0, height * 3 // 4, width, height], fill=tuple(c // 3 for c in colour))
    draw.text((width // 12, height * 4 // 5), title, fill=(240, 240, 240), font_size=max(14, width // 16))
    image.save(path, quality=88)


for title, year, colour, genre, rating in FILMS:
    path = folder('movies', '%s (%d)' % (title, year))
    shutil.copy(clip, os.path.join(path, '%s (%d).avi' % (title, year)))
    art(os.path.join(path, 'poster.jpg'), (600, 900), colour, title)
    art(os.path.join(path, 'fanart.jpg'), (1920, 1080), colour, title)
    write(os.path.join(path, '%s (%d).nfo' % (title, year)),
          '<movie><title>%s</title><year>%d</year><premiered>%d-05-04</premiered><rating>%s</rating><plot>%s</plot>'
          '<tagline>Somebody has to answer.</tagline><runtime>112</runtime><genre>%s</genre><director>A. Example</director>'
          '<actor><name>B. Example</name><role>The keeper</role></actor></movie>\n'
          % (title, year, year, rating, PLOT, genre))

show = folder('tvshows', 'Lighthouse Road')
art(os.path.join(show, 'poster.jpg'), (600, 900), (54, 48, 104), 'Lighthouse Road')
art(os.path.join(show, 'fanart.jpg'), (1920, 1080), (54, 48, 104), 'Lighthouse Road')
write(os.path.join(show, 'tvshow.nfo'), '<tvshow><title>Lighthouse Road</title><year>2022</year><plot>%s</plot>'
      '<genre>Drama</genre></tvshow>\n' % PLOT)
for number in (1, 2, 3):
    name = 'Lighthouse Road S01E%02d' % number
    shutil.copy(clip, os.path.join(folder('tvshows', 'Lighthouse Road', 'Season 1'), name + '.avi'))
    write(os.path.join(show, 'Season 1', name + '.nfo'), '<episodedetails><title>Part %d</title><season>1</season>'
          '<episode>%d</episode><aired>2022-03-%02d</aired><plot>%s</plot></episodedetails>\n' % (number, number, number, PLOT))

for number, tone in enumerate((220, 330, 440), 1):
    song = os.path.join(folder('music', 'Example Trio', 'First Tones'), '%02d Tone %d.wav' % (number, tone))
    with wave.open(song, 'wb') as out:
        out.setnchannels(1)
        out.setsampwidth(2)
        out.setframerate(48000)
        out.writeframes(b''.join(struct.pack('<h', int(6000 * math.sin(2 * math.pi * tone * i / 48000)))
                                 for i in range(48000 * 4)))
    tag(song, TIT2='Tone %d' % tone, TPE1='Example Trio', TPE2='Example Trio', TALB='First Tones', TRCK='%d' % number,
        TYER='2020', TCON='Test')

for number, colour in enumerate(((120, 40, 40), (40, 120, 60), (50, 60, 140), (130, 110, 40)), 1):
    art(os.path.join(folder('pictures'), 'Picture %d.jpg' % number), (1600, 1000), colour, 'Picture %d' % number)
shutil.copy(clip, os.path.join(root, 'clip.avi'))
