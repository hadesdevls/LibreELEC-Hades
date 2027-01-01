#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# Draws the pictures of the public documents of LibreELEC Hades (README.md and docs/): the header, the map of what each
# screen gets, the tour of the screens, the version badge, and the diagram of the path of a video.
#
#   make-docs-images.py --tree <root of the LibreELEC Hades tree> --version 1.1 [--out docs/images] [--tour]
#                       [--social <a .png>]
#
# All of them have the light of the mark, drawn or coloured by the code that draws the splash screens of the build
# (packages/mediacenter/kodi/brand/src/make-brand-images.py), and the name in Jost:
#   - header.png: the edge of a great eclipse from side to side at the instant of its first light, the name in its
#     shade; header.webp: the same, in which that light goes along the edge to its place, one time. It is a tile of
#     black with round corners, which is right on a light page and on a dark one;
#   - film-to-screen.webp: what each kind of film goes out as to each kind of screen: the films are in the shade of the
#     eclipse, and its light falls on what reaches the screen as the film carries it;
#   - tour.webp: some of the screens of docs/images one after another, each melting into the next (--tour; it is made
#     from the pictures that are there, so after changing one of them).
# With --social FILE, also the picture that GitHub shows beside a link to the project (it is uploaded in its
# settings, so it is not one of the tree's). The badge and the diagram, this one for a light page and for a dark one,
# are SVG written here with the system's sans-serif type, which GitHub draws sharp at any size.
# Needs Python 3 with Pillow (FreeType, WebP) and NumPy; --no-header draws only the SVGs, which need nothing.
import argparse
import importlib.util
import os
import types

import numpy as np
from PIL import Image, ImageDraw, ImageFont

ARGS = None


def brand_module():
    path = os.path.join(ARGS.tree, 'packages', 'mediacenter', 'kodi', 'brand', 'src', 'make-brand-images.py')
    spec = importlib.util.spec_from_file_location('hades_brand', path)
    mod = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(mod)
    mod.ARGS = types.SimpleNamespace(
        jost=os.path.join(ARGS.tree, 'packages', 'mediacenter', 'kodi', 'brand', 'src', 'Jost-VariableFont_wght.ttf'))
    return mod


def tile(b, light, grain=True):
    """Light on a tile of black with round corners, as 8 bits with transparency."""
    h, w = light.shape[:2]
    to8 = b.to8 if grain else lambda v, base=None: np.rint(np.clip(v, 0.0, 1.0) * 255.0).astype(np.uint8)
    out = np.empty((h, w, 4), np.uint8)
    out[..., :3] = to8(b.TILE[None, None, :] + light * (1.0 - b.TILE[None, None, :]), b.TILE)
    out[..., 3] = np.clip(np.rint(b.rounded(w, h, 40) * 255.0), 0, 255).astype(np.uint8)
    return out


def said(path, size, more=''):
    print('%-28s %4dx%-4d %8d bytes%s' % (os.path.basename(path), size[0], size[1], os.path.getsize(path), more))


def horizon(b, w, h, radius, top, px, first=1.0, point=1.0, streak=1.0, ss=2):
    """The edge of an eclipse much wider than the picture: (h, w, 3). top is the height of its middle, px where its
    first light is, and first, point and streak how much there is of the light on that side, of the point and of the
    line that a lens draws from it (1: all)."""
    y, x = np.mgrid[0:h * ss, 0:w * ss].astype(np.float64)
    x, y = (x + 0.5) / ss, (y + 0.5) / ss
    cx, cy = w / 2.0, top + radius
    d = np.hypot(x - cx, y - cy) - radius
    out = np.clip(d, 0.0, None)
    outside = d >= 0.0
    along = np.abs(x - px)
    side = np.exp(-(along / (0.42 * w)) ** 1.5)
    rim = np.where(outside, np.exp(-((d / 1.6) ** 2)), np.exp(-((d / 0.8) ** 2)))
    light = (0.05 + first * 0.95 * side ** 1.4) * (1.5 * rim + 0.55 * np.exp(-out / 17.6) * outside)
    light += (0.10 + first * 0.90 * side) * 0.20 * np.exp(-out / 82.0) * outside
    py = cy - radius * np.sqrt(1.0 - ((px - cx) / radius) ** 2)
    q = np.hypot(x - px, y - py)
    behind = np.where(outside, 1.0, np.exp(-((d / 3.0) ** 2)))  # the disc hides it
    light += point * (2.8 * np.exp(-((q / 5.5) ** 2)) + 0.80 * np.exp(-q / 24.0)) * behind
    # the line that a lens draws from it: it ends inside the picture
    line = np.exp(-(((y - py) / 1.1) ** 2)) * np.exp(-along / 240.0) * (1.0 - b.smoothstep(220.0, 0.92 * (w - px), along))
    light += streak * point * 0.42 * line * behind
    k = (0.85 * np.exp(-q / 110.0))[..., None]
    img = 1.0 - np.exp(-1.6 * light[..., None] * (b.SILVER * (1.0 - k) + b.WARM * k))
    img = np.clip(img - 0.4 / 255.0, 0.0, None) / (1.0 - 0.4 / 255.0)
    return img.reshape(h, ss, w, ss, 3).mean(axis=(1, 3))


FPS = 25
PLACE = 1330.0  # where the first light of the header rests


def header(b):
    """The picture at the head of the README, wide and low as a film on a scope screen, still and in motion."""
    w, h = 1920, 300
    name = b.text_mask('HADES', 88, 300, tracking=0.46)
    small = b.text_mask('LibreELEC', 30, 400, tracking=0.18)

    def picture(px=PLACE, first=1.0, point=1.0, grain=True):
        light = horizon(b, w, h, 3000.0, 84.0, px, first, point)
        b.put(light, small, (w - small.shape[1]) / 2.0, 142, b.SMALL)
        b.put(light, name, (w - name.shape[1]) / 2.0, 142 + small.shape[0] + 30, b.NAME_TOP, b.NAME_BOTTOM)
        return Image.fromarray(tile(b, light, grain), 'RGBA')

    still = picture()
    path = os.path.join(ARGS.out, 'header.png')
    still.save(path, optimize=True)
    said(path, still.size)
    # It begins and ends in the picture itself, so whoever sees no motion sees the header, and it plays one time.
    # (Without grain while it moves: nobody sees the steps of a gradient in a twenty-fifth of a second, and the grain
    # is what makes a file heavy. Every picture is kept whole: where only what changes is kept, WebP takes nearly
    # black for black, and a box shows.)
    moving = [picture(px, first, point, grain=False) for px, first, point in sunrise()]
    path = os.path.join(ARGS.out, 'header.webp')
    still.save(path, save_all=True, append_images=moving + [still], duration=[1200] + [1000 // FPS] * len(moving) + [1000],
               loop=1, quality=88, method=6, alpha_quality=90, kmin=0, kmax=1)
    said(path, still.size, ', %d pictures' % (len(moving) + 2))


def sunrise():
    """Where the light is and how much there is of it, at each picture of the motion: it goes in half a second, comes
    up at the left, and goes along the edge to its place in a second and a half, where it flares and settles."""
    def ease(t):
        t = min(max(t, 0.0), 1.0)
        return t * t * (3.0 - 2.0 * t)
    out = []
    for n in range(1, int(2.6 * FPS)):
        t = n / FPS
        if t < 0.6:
            out.append((PLACE, 1.0 - ease(t / 0.5), (1.0 - ease(t / 0.3)) ** 2))
        else:
            u = t - 0.6
            flash = 0.5 * np.exp(-(((u - 1.45) / 0.18) ** 2))
            out.append((420.0 + (PLACE - 420.0) * ease(u / 1.5), ease(u / 0.9) + 0.3 * flash, 0.55 * ease(u / 0.5) + 0.45 * ease((u - 0.9) / 0.6) + flash))
    return out


# What each format goes out as with the settings as they come: the table of docs/settings.md, "What each format of video
# is sent as", in a word or two. Each cell: what reaches the screen, what else is to be said, and whether it is as the
# film carries it.
SCREENS = [('tv', 'Dolby Vision TV'), ('plus', 'HDR10+ TV'), ('projector', 'HDR10 TV or projector'), ('monitor', 'Screen without HDR')]
FILMS = [
    ('Dolby Vision', 'Profiles 5, 7, 8.1 and 10.1', [('Dolby Vision', 'every frame, FEL included', 1), ('HDR10', 'or HDR10+ if you choose', 0),
                                                     ('HDR10', 'fitted to it if you choose', 0), ('SDR', 'rebuilt and mapped', 0)]),
    ('HDR10+', 'With the data of every frame', [('HDR10', 'HDR10+ where it takes it', 0), ('HDR10+', '', 1), ('HDR10', '', 0), ('SDR', 'mapped', 0)]),
    ('HDR10', '4K discs and streams', [('HDR10', 'or made Dolby Vision', 1), ('HDR10', '', 1), ('HDR10', '', 1), ('SDR', 'mapped', 0)]),
    ('HLG', 'Television and phones', [('HLG', '', 1), ('HLG', '', 1), ('HLG', '', 1), ('SDR', 'mapped', 0)]),
    ('SDR', 'Blu-ray, DVD and streams', [('SDR', 'or in Dolby Vision too', 1), ('SDR', '', 1), ('SDR', '', 1), ('SDR', '', 1)])]
SCREENS_3D = [('two', '3D TV or projector'), ('lines', 'Passive 3D TV'), ('glasses', 'AR glasses'), ('flat', 'Any other screen')]
FILM_3D = ('3D', 'Blu-ray 3D and MV-HEVC', [('Frame packing', 'each eye whole, HDR too', 1), ('Line by line', 'an eye on every other line', 1),
                                            ('Side by side', 'full width, each eye whole', 1), ('2D', 'the same film, flat', 0)])


def film_to_screen(b):
    """What each kind of film goes out as to each kind of screen."""
    w, h = 2000, 1190
    edge = 596  # where the disc ends, at the middle of the picture
    # the great eclipse of the header, on its side: the films are in its shade, and the light goes to the screens
    light = np.rot90(horizon(b, h, w, 2600.0, w - edge, 240.0, first=0.85, streak=0.0), k=-1).copy()
    down = np.exp(-2.0 * (np.pi * np.fft.fftfreq(h)) ** 2)[:, None]
    across = np.exp(-2.0 * (np.pi * np.fft.rfftfreq(w)) ** 2)[None, :]

    def blur(a, sigma):
        s = sigma * sigma
        return np.clip(np.fft.irfft2(np.fft.rfft2(a) * down ** s * across ** s, s=a.shape), 0.0, None)

    def over(more):
        light[:] = 1.0 - (1.0 - light) * (1.0 - np.clip(more, 0.0, 1.0))

    fonts = {}

    def text(x, y, words, px, weight, ink):
        """A line of text from x whose baseline is y, drawn twice as large (b.text_mask() has no room under it)."""
        if (px, weight) not in fonts:
            fonts[px, weight] = ImageFont.truetype(b.ARGS.jost, px * 2, layout_engine=ImageFont.Layout.BASIC)
            fonts[px, weight].set_variation_by_axes([weight])
        mask = Image.new('L', (w * 2, px * 6), 0)
        ImageDraw.Draw(mask).text((x * 2, px * 4), words, fill=255, font=fonts[px, weight], anchor='ls')
        mask = np.asarray(mask.resize((w, px * 3), Image.LANCZOS), np.float64)[..., None] / 255.0
        top = int(round(y)) - px * 2
        part = light[top:top + px * 3]
        mask = mask[:part.shape[0]]
        part[:] = part * (1.0 - mask) + np.asarray(ink) * mask
        return top, mask[..., 0]

    grid = [660, 1000, 1340, 1680]
    white, soft, dim = b.NAME_TOP * 0.97, np.array([0.66, 0.69, 0.75]), np.array([0.50, 0.53, 0.59])
    warm = b.WARM * 0.55 + b.SILVER * 0.45
    glow = np.zeros((h, w))  # of what arrives as it is, and of the screens
    lines = Image.new('F', (w * 2, h * 2), 0.0)
    draw = ImageDraw.Draw(lines)

    def row(y, film):
        name, about, cells = film
        text(84, y, name, 42, 500, white)
        text(84, y + 40, about, 27, 400, soft)
        for x, (what, more, same) in zip(grid, cells):
            top, mask = text(x, y, what, 38, 500 if same else 400, white if same else soft)
            if same:
                glow[top:top + mask.shape[0]] += mask * 0.9
            if more:
                text(x, y + 40, more, 27, 400, soft if same else dim)

    def shape(kind, x, y):
        """A screen, or what is worn or hung in its place, drawn in light: 132 by 78 from (x, y)."""
        fill = {'tv': 0.95, 'plus': 0.55, 'projector': 0.50, 'monitor': 0.05, 'two': 0.45, 'lines': 0.0, 'glasses': 0.40, 'flat': 0.12}[kind]
        lit = Image.new('L', (264, 156), 0)
        inside = ImageDraw.Draw(lit)

        def box(x0, y0, x1, y1, r=7, much=0.9, filled=True):
            draw.rounded_rectangle([(x + x0) * 2, (y + y0) * 2, (x + x1) * 2, (y + y1) * 2], radius=r * 2, outline=much, width=5)
            if filled:
                inside.rounded_rectangle([x0 * 2, y0 * 2, x1 * 2, y1 * 2], radius=r * 2, fill=255)

        def line(x0, y0, x1, y1, much=0.9):
            draw.line([(x + x0) * 2, (y + y0) * 2, (x + x1) * 2, (y + y1) * 2], fill=much, width=5)

        if kind in ('tv', 'plus', 'flat'):
            box(0, 0, 122, 68)
            line(34, 77, 88, 77)
        elif kind == 'monitor':
            box(8, 0, 114, 60)
            line(61, 60, 61, 76)
            line(40, 77, 82, 77)
        elif kind == 'projector':
            box(0, 26, 52, 56, 6, filled=False)
            draw.ellipse([(x + 34) * 2, (y + 34) * 2, (x + 47) * 2, (y + 47) * 2], outline=0.9, width=5)
            inside.polygon([(112, 76), (244, 0), (244, 154), (112, 88)], fill=255)
            line(122, 0, 122, 77)
        elif kind == 'two':
            box(16, 0, 124, 60, much=0.45, filled=False)
            box(0, 16, 108, 76)
        elif kind == 'lines':
            box(0, 0, 122, 68, filled=False)
            for n in range(6):
                line(10, 11 + n * 9.2, 112, 11 + n * 9.2, 0.75 if n % 2 == 0 else 0.22)
        elif kind == 'glasses':
            box(0, 20, 54, 60, 15)
            box(68, 20, 122, 60, 15)
            line(54, 33, 68, 33)
        mask = np.asarray(lit.resize((132, 78), Image.LANCZOS), np.float64) / 255.0
        if kind in ('tv', 'plus', 'monitor', 'two', 'flat'):  # as a sky before the sun comes up
            mask = mask * np.linspace(0.45, 1.0, 78)[:, None] ** 1.3
        if kind == 'projector':  # the light opens towards the screen, and is spread thinner there
            mask = mask * np.linspace(1.0, 0.35, 132)[None, :]
        part = light[y:y + 78, x:x + 132]
        part[:] = 1.0 - (1.0 - part) * (1.0 - np.clip(mask * fill, 0.0, 1.0)[..., None] * warm)
        glow[y:y + 78, x:x + 132] += mask * fill * 1.5

    text(84, 82, 'What you play', 27, 400, dim)
    text(grid[0], 82, 'What reaches your screen', 27, 400, dim)
    text(grid[2], 82, 'Lit: just as the film carries it', 27, 400, dim)
    for x, (kind, name) in zip(grid, SCREENS):
        shape(kind, x, 124)
        text(x, 250, name, 29, 500, white)
    for i, film in enumerate(FILMS):
        row(342 + i * 106, film)
    for x, (kind, name) in zip(grid, SCREENS_3D):
        shape(kind, x, 882)
        text(x, 1008, name, 29, 500, white)
    row(1096, FILM_3D)
    # between the two halves, a line that fades at both ends
    for i in range(300):
        t = i / 299.0
        draw.line([(grid[0] + t * 1240) * 2, 842 * 2, (grid[0] + (t + 1 / 299.0) * 1240) * 2, 842 * 2], fill=float(0.20 * min(1.0, 4.0 * t + 0.2, 4.0 * (1.0 - t))), width=3)
    ink = np.asarray(lines, np.float32).reshape(h, 2, w, 2).mean(axis=(1, 3))
    over(ink[..., None] * b.SILVER)
    over((0.55 * blur(glow, 7.0) + 0.55 * blur(glow, 26.0))[..., None] * warm)
    path = os.path.join(ARGS.out, 'film-to-screen.webp')
    Image.fromarray(tile(b, np.clip(light, 0.0, 1.0)), 'RGBA').save(path, quality=92, method=6)
    said(path, (w, h))


def social(b, path):
    """The picture beside a link to the project, 1280 by 640: the mark, the name and what it does. It is seen small."""
    w, h, radius = 1280, 640, 110
    light = b.mark(w, h, w / 2.0, 190.0, radius, streak=(1.8, 3.2))
    small = b.text_mask('LibreELEC', 40, 400, tracking=0.16)
    name = b.text_mask('HADES', 112, 300, tracking=0.40)
    b.put(light, small, (w - small.shape[1]) / 2.0, 342, b.SMALL)
    b.put(light, name, (w - name.shape[1]) / 2.0, 342 + small.shape[0] + 34, b.NAME_TOP, b.NAME_BOTTOM)
    font = ImageFont.truetype(b.ARGS.jost, 34, layout_engine=ImageFont.Layout.BASIC)
    font.set_variation_by_axes([400])
    line = 'Dolby Vision with FEL, HDR10+, HD audio and 3D from your PC'
    ink = Image.new('L', (w, h), 0)
    ImageDraw.Draw(ink).text((w / 2.0, 572), line, fill=255, font=font, anchor='ms')
    b.put(light, np.asarray(ink, np.float64) / 255.0, 0, 0, b.SMALL)
    tile = b.TILE[None, None, :] + light * (1.0 - b.TILE[None, None, :])
    Image.fromarray(b.to8(tile, b.TILE), 'RGB').save(path, optimize=True)
    said(path, (w, h))


TOUR = ('home.jpg', 'title-page.jpg', 'player.jpg', 'player-information.jpg', 'player-information-dolby-vision.jpg', 'library.jpg')


def tour():
    """Screens of the build, one melting into the next. Each stays for three seconds; only the melting is motion."""
    w, h, steps = 1280, 720, 10
    shots = [np.asarray(Image.open(os.path.join(ARGS.out, n)).convert('RGB').resize((w, h), Image.LANCZOS), np.float32)
             for n in TOUR]
    frames, times = [], []
    for i, shot in enumerate(shots):
        after = shots[(i + 1) % len(shots)]
        frames.append(shot)
        times.append(3000)
        for n in range(1, steps):
            t = n / steps
            t = t * t * (3.0 - 2.0 * t)
            frames.append(shot * (1.0 - t) + after * t)
            times.append(50)
    first, *rest = [Image.fromarray(np.rint(f).astype(np.uint8), 'RGB') for f in frames]
    path = os.path.join(ARGS.out, 'tour.webp')
    first.save(path, save_all=True, append_images=rest, duration=times, loop=0, quality=72, method=6, kmin=0, kmax=1)
    said(path, (w, h), ', %d pictures' % len(frames))


FONT = "-apple-system, BlinkMacSystemFont, 'Segoe UI', 'Noto Sans', Helvetica, Arial, sans-serif"

THEMES = {
    'dark': dict(card='#161b22', edge='#30363d', title='#e6edf3', text='#9198a1', line='#6e7681',
                 accent='#ffdeb3', accent_text='#ffdeb3', hades_card='#1d1a16', hades_edge='#6b5a43',
                 note='#9198a1', note_edge='#3d444d'),
    'light': dict(card='#f6f8fa', edge='#d1d9e0', title='#1f2328', text='#59636e', line='#8c959f',
                  accent='#b3742f', accent_text='#8a5419', hades_card='#fbf6ef', hades_edge='#d8b98f',
                  note='#59636e', note_edge='#d1d9e0'),
}


def esc(s):
    return s.replace('&', '&amp;').replace('<', '&lt;').replace('>', '&gt;')


def signal_path(theme):
    c = THEMES[theme]
    W, H = 1000, 330
    cards = [
        ('THE FILM', ['Dolby Vision 5, 7 and 8.1,', 'HDR10+, HDR10, HLG, SDR', 'and 3D, from a file,', 'a disc or a stream']),
        ('HADES, ON YOUR PC', ['decodes it on the graphics,', 'rebuilds the full picture', 'from both layers of a disc,', 'with metadata for each frame']),
        ('HDMI', ['the Dolby Vision signal,', 'its metadata inside the', 'picture, which has to', 'arrive bit for bit']),
        ('YOUR TV', ['in its Dolby Vision mode,', 'maps each frame to its', 'own screen, as with a', 'Dolby Vision player']),
    ]
    x0, y0, cw, ch, gap = 16, 24, 220, 168, 32
    parts = ['<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 %d %d" width="%d" height="%d" role="img" '
             'aria-labelledby="t d">' % (W, H, W, H),
             '<title id="t">How a video reaches your TV</title>',
             '<desc id="d">The film is decoded by the graphics, Hades rebuilds the full picture with its '
             'enhancement layer and the metadata of every frame, HDMI carries it as the Dolby Vision signal, and '
             'the TV maps it in its own Dolby Vision mode. If anything does not qualify, the video plays as HDR10 '
             'or SDR, and the player information says why.</desc>',
             '<g font-family="%s">' % FONT]
    for i, (title, lines) in enumerate(cards):
        x = x0 + i * (cw + gap)
        hades = i == 1
        parts.append('<rect x="%d" y="%d" width="%d" height="%d" rx="12" fill="%s" stroke="%s" stroke-width="%s"/>'
                     % (x, y0, cw, ch, c['hades_card'] if hades else c['card'],
                        c['hades_edge'] if hades else c['edge'], '1.5' if hades else '1'))
        parts.append('<text x="%d" y="%d" font-size="12" font-weight="600" letter-spacing="1.2" fill="%s">%s</text>'
                     % (x + 18, y0 + 32, c['accent_text'] if hades else c['text'], esc(title)))
        for j, line in enumerate(lines):
            parts.append('<text x="%d" y="%d" font-size="14" fill="%s">%s</text>'
                         % (x + 18, y0 + 66 + j * 23, c['title'], esc(line)))
        if i < len(cards) - 1:
            ax, ay = x + cw + 4, y0 + ch / 2.0
            bx = x + cw + gap - 4
            parts.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s" stroke-width="1.5"/>'
                         % (ax, ay, bx - 7, ay, c['line']))
            parts.append('<path d="M %.1f %.1f L %.1f %.1f L %.1f %.1f Z" fill="%s"/>'
                         % (bx, ay, bx - 8, ay - 4.5, bx - 8, ay + 4.5, c['line']))
    # the eclipse, small, at the corner of the card of Hades: the point of first light
    hx = x0 + (cw + gap)
    cx, cy, r = hx + cw - 26, y0 + 27, 9
    parts.append('<circle cx="%d" cy="%d" r="%d" fill="none" stroke="%s" stroke-width="1.6"/>' % (cx, cy, r, c['accent']))
    parts.append('<circle cx="%.1f" cy="%.1f" r="2.6" fill="%s"/>' % (cx + r * 0.75, cy - r * 0.66, c['accent']))
    # the way back: from Hades, down to a note
    bx, by = hx + cw / 2.0, y0 + ch
    ny = by + 46
    parts.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s" stroke-width="1.5" stroke-dasharray="4 4"/>'
                 % (bx, by + 4, bx, ny - 8, c['line']))
    parts.append('<path d="M %.1f %.1f L %.1f %.1f L %.1f %.1f Z" fill="%s"/>'
                 % (bx, ny - 1, bx - 4.5, ny - 9, bx + 4.5, ny - 9, c['line']))
    nw, nh = 700, 58
    nx = bx - 110
    parts.append('<rect x="%.1f" y="%d" width="%d" height="%d" rx="10" fill="none" stroke="%s" stroke-width="1" '
                 'stroke-dasharray="5 4"/>' % (nx, ny, nw, nh, c['note_edge']))
    parts.append('<text x="%.1f" y="%d" font-size="14.5" fill="%s"><tspan font-weight="600" fill="%s">'
                 'If the video, the TV, the link or the driver does not qualify,</tspan></text>'
                 % (nx + 18, ny + 24, c['title'], c['title']))
    parts.append('<text x="%.1f" y="%d" font-size="14.5" fill="%s">the video plays as HDR10 or SDR, with no black '
                 'screen, and the player information says why.</text>' % (nx + 18, ny + 45, c['note']))
    parts.append('</g></svg>')
    path = os.path.join(ARGS.out, 'signal-path-%s.svg' % theme)
    open(path, 'w', encoding='utf-8', newline='\n').write('\n'.join(parts) + '\n')
    print('%-28s %8d bytes' % (os.path.basename(path), os.path.getsize(path)))


def badge():
    # One badge for both themes: it has its own background, black with the light of the mark.
    W, H, split = 196, 28, 150
    s = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" viewBox="0 0 %d %d" role="img" '
         'aria-label="LibreELEC Hades %s">' % (W, H, W, H, ARGS.version),
         '<title>LibreELEC Hades %s</title>' % ARGS.version,
         '<clipPath id="c"><rect width="%d" height="%d" rx="7"/></clipPath>' % (W, H),
         '<g clip-path="url(#c)">',
         '<rect width="%d" height="%d" fill="#0b0d12"/>' % (split, H),
         '<rect x="%d" width="%d" height="%d" fill="#ffdeb3"/>' % (split, W - split, H),
         '</g>',
         '<rect x="0.5" y="0.5" width="%d" height="%d" rx="6.5" fill="none" stroke="#3a3f4a" stroke-opacity="0.6"/>'
         % (W - 1, H - 1),
         '<circle cx="15" cy="14" r="6.2" fill="none" stroke="#dbe6ff" stroke-width="1.5"/>',
         '<circle cx="19.6" cy="9.9" r="2" fill="#ffdeb3"/>',
         '<g font-family="%s" font-size="12.5">' % FONT,
         '<text x="30" y="18.6" fill="#a7b0c0" textLength="56" lengthAdjust="spacingAndGlyphs">LibreELEC</text>',
         '<text x="91" y="18.6" fill="#ffffff" font-weight="600" letter-spacing="1.4" textLength="50" '
         'lengthAdjust="spacingAndGlyphs">HADES</text>',
         '<text x="%.1f" y="18.6" fill="#1a140c" font-weight="700" text-anchor="middle">%s</text>'
         % ((split + W) / 2.0, ARGS.version),
         '</g></svg>']
    path = os.path.join(ARGS.out, 'version.svg')
    open(path, 'w', encoding='utf-8', newline='\n').write('\n'.join(s) + '\n')
    print('%-28s %8d bytes' % ('version.svg', os.path.getsize(path)))


def main():
    global ARGS
    p = argparse.ArgumentParser()
    p.add_argument('--tree', required=True)
    p.add_argument('--version', required=True)
    p.add_argument('--out', default=None)
    p.add_argument('--no-header', action='store_true', help='only the SVGs (no Pillow and NumPy needed)')
    p.add_argument('--tour', action='store_true', help='also tour.webp, from the screens in the folder')
    p.add_argument('--social', default=None, metavar='FILE', help='also the picture for links to the project')
    ARGS = p.parse_args()
    ARGS.out = ARGS.out or os.path.join(ARGS.tree, 'docs', 'images')
    os.makedirs(ARGS.out, exist_ok=True)
    if not ARGS.no_header:
        header(brand_module())
        film_to_screen(brand_module())
    if ARGS.social:
        social(brand_module(), ARGS.social)
    if ARGS.tour:
        tour()
    badge()
    for theme in ('dark', 'light'):
        signal_path(theme)


if __name__ == '__main__':
    main()
